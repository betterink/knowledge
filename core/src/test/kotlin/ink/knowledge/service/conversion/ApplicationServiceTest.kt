package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleReviewException
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.Choice
import ink.knowledge.models.conversion.ConflictResolution
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.MergeConflict
import ink.knowledge.models.conversion.OffsetSplice
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.ResolutionChoice
import ink.knowledge.models.conversion.ReviewableEdit
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.SourceRequest
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredConflict
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredResolution
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.conflict
import ink.knowledge.repository.conversion.observeSource
import ink.knowledge.repository.conversion.openConflict
import ink.knowledge.repository.conversion.prepare
import ink.knowledge.repository.conversion.publication
import ink.knowledge.repository.conversion.recordResolution
import ink.knowledge.repository.conversion.transformations
import ink.knowledge.service.ai.AiService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conversion.application.Leaf
import ink.knowledge.util.conversion.application.publishedSplices
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.getAs
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.flow.take
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import java.nio.file.Files
import java.nio.file.attribute.BasicFileAttributes
import java.sql.DriverManager
import java.util.UUID
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertTrue

class ApplicationServiceTest {
    private val tasks = "- [ ] ship\n- [ ] test\n- [ ] deploy\n"
    private val root = VaultFactory.create().also { Files.writeString(it.resolve("Tasks.md"), tasks) }
    private val vault = VaultFactory.properties(root).let { it.copy(excluded = it.excluded + ".knowledge-publication") }
    private val files = FileService(vault)
    private val directory = Files.createTempDirectory("conversions")
    private val publisher = PublicationService(files, vault, ConversionProperties(System.getProperty("publicationHelper")))
    private val repository = ConversionRepository(openDatabase(directory))
    private val note = root.resolve("Tasks.md")
    private val service = restarted()
    private val ai = ApplicationConfig("application.conf").property("ai").getAs<AiProperties>()
    private val base = files.version("Tasks.md").hash
    private val ship = tick("ship")
    private val test = tick("test")
    private val deploy = tick("deploy")
    private val choice = Ambiguous("choice", listOf(Choice("test", test), Choice("deploy", deploy)))

    @Test
    fun acceptAllAppliesEveryUnambiguousEditInOneWriteAndLeavesTheChoicePending() {
        insert(recognised(ship, choice))
        val receipt = service.apply("all")
        val expected =
            listOf(
                ProposalApplication("ship", ProposalState.APPLIED, listOf("ship-stroke")),
                ProposalApplication("test", ProposalState.PENDING, emptyList()),
                ProposalApplication("deploy", ProposalState.PENDING, emptyList()),
            )
        assertEquals(ApplicationReceipt("all", expected, files.version("Tasks.md").hash), receipt)
        assertEquals(ticked("ship"), appliedTasks())
    }

    @Test
    fun choosingAfterAcceptAllAppliesOnTopAndSpendsTheSibling() {
        insert(recognised(ship, choice))
        service.apply("all")
        assertEquals(
            ProposalApplication("deploy", ProposalState.APPLIED, listOf("deploy-stroke")),
            service.apply("deploy").proposals.single(),
        )
        assertEquals(ticked("ship", "deploy"), appliedTasks())
        assertEquals(listOf(ProposalState.SPENT, ProposalState.APPLIED), service.apply("choice").proposals.map { it.state })
        assertEquals(
            listOf(ProposalState.APPLIED, ProposalState.SPENT, ProposalState.APPLIED),
            service.apply("all").proposals.map { it.state },
        )
    }

    @Test
    fun independentEditsAppliedOneAtATimeBothLand() {
        insert(recognised(ship, test))
        assertEquals(
            ProposalState.APPLIED,
            service
                .apply("test")
                .proposals
                .single()
                .state,
        )
        assertEquals(
            ProposalState.APPLIED,
            service
                .apply("ship")
                .proposals
                .single()
                .state,
        )
        assertEquals(ticked("ship", "test"), appliedTasks())
    }

    @Test
    fun applyingAnAmbiguousEditAppliesNothing() {
        insert(recognised(choice))
        assertEquals(listOf(ProposalState.PENDING, ProposalState.PENDING), service.apply("choice").proposals.map { it.state })
        assertEquals(tasks, appliedTasks())
    }

    @Test
    fun retryAfterRestartReturnsTheSameReceipt() {
        insert(recognised(ship))
        val receipt = service.apply("ship")
        assertEquals(receipt, restarted().apply("ship"))
        assertEquals(ticked("ship"), appliedTasks())
    }

    @Test
    fun retriesNeverWriteAgain() {
        insert(recognised(ship))
        val receipt = service.apply("ship")
        val key = fileKey()
        val desktop = appliedTasks() + "- [ ] review\n"
        Files.writeString(note, desktop)
        repeat(20) { assertEquals(receipt, service.apply("ship")) }
        assertEquals(key, fileKey())
        assertEquals(desktop, appliedTasks())
    }

    @Test
    fun exchangeBeforeACrashIsRecordedOnceAfterALaterDesktopEdit() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        exchange(attempt, tasks)
        val desktop = ticked("ship") + "- [ ] review\n"
        Files.writeString(note, desktop)
        restarted().recover()
        val receipt = service.apply("ship")
        assertEquals(ProposalState.APPLIED, receipt.proposals.single().state)
        assertEquals(sha256(ticked("ship").encodeToByteArray()), receipt.resultingSourceHash)
        assertEquals(desktop, appliedTasks())
    }

    @Test
    fun preparedAttemptWithoutAnExchangeIsAbandonedAndRetried() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        restarted().recover()
        assertEquals(PublicationState.ABANDONED, repository.transaction { publication(attempt.publicationId) }?.state)
        assertEquals(tasks, appliedTasks())
        service.apply("ship")
        assertEquals(ticked("ship"), appliedTasks())
    }

    @Test
    fun displacedDesktopEditStaysReviewable() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        val desktop = tasks.replace("ship", "sail")
        Files.writeString(note, desktop)
        exchange(attempt, desktop)
        restarted().recover()
        val conflict = conflicts().single()
        assertEquals(listOf(tasks, desktop, ticked("ship")), listOf(conflict.base, conflict.proposed, conflict.observed))
        assertEquals(desktop, publisher.slot(attempt.publicationId)?.decodeToString())
    }

    @Test
    fun editTheDesktopAlreadyMadeIsAcknowledgedWithoutAWrite() {
        insert(recognised(ship))
        Files.writeString(note, ticked("ship"))
        val key = fileKey()
        val expected = ProposalApplication("ship", ProposalState.APPLIED, listOf("ship-stroke"))
        assertEquals(ApplicationReceipt("ship", listOf(expected)), service.apply("ship"))
        assertEquals(key, fileKey())
    }

    @Test
    fun changedSourceKeepsBothEditsAndHoldsTheDisputedOne() {
        insert(recognised(ship, test))
        Files.writeString(note, tasks.replace("test", "verify") + "- [ ] review\n")
        val receipt = service.apply("all")
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.CONFLICT), receipt.proposals.map { it.state })
        assertEquals(ticked("ship").replace("test", "verify") + "- [ ] review\n", appliedTasks())
        assertEquals(receipt.proposals.last().conflictId, conflicts().single().conflictId)
        assertEquals(receipt, restarted().apply("all"))
        assertEquals(1, conflicts().size)
    }

    @Test
    fun publishedEditsAreRecordedWhereTheyLandedWithTheirProposals() {
        insert(recognised(ship, test))
        service.apply("test")
        val published = files.version("Tasks.md").hash
        val desktop = "intro\n" + ticked("test")
        Files.writeString(note, desktop)
        repeat(2) { service.apply("ship") }
        val box = desktop.indexOf("[ ] ship")
        val chain = transformations(base, published)
        assertEquals(listOf(listOf("test"), emptyList(), listOf("ship")), chain.map { it.appliedProposalIds })
        assertEquals(listOf(OffsetSplice(0, 0, 6)), chain[1].splices)
        assertEquals(listOf(OffsetSplice(box, box + 3, 3)), chain[2].splices)
        assertEquals(files.version("Tasks.md").hash, chain.last().toSourceHash)
    }

    @Test
    fun deletingOneRepeatedLineKeepsTheExactReviewedRange() {
        val captured = "- [ ] ship\n- [ ] ship\n"
        val delete = ship.copy(splices = listOf(Splice(11, 22, "")))
        assertEquals(
            delete.splices,
            publishedSplices(captured, emptyList(), listOf(Leaf("ship", delete, false)), captured, "- [ ] ship\n"),
        )
    }

    @Test
    fun editTheDesktopMadeCarriesNoProposal() {
        insert(recognised(ship))
        repository.transaction { observeSource("Tasks.md", tasks) }
        Files.writeString(note, ticked("ship"))
        service.apply("ship")
        assertEquals(listOf(emptyList()), transformations(base).map { it.appliedProposalIds })
    }

    @Test
    fun displacedDesktopEditIsItsOwnRevision() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        val desktop = tasks.replace("test", "verify")
        Files.writeString(note, desktop)
        exchange(attempt, desktop)
        restarted().recover()
        val chain = transformations(base)
        assertEquals(sha256(desktop.encodeToByteArray()), chain.first().toSourceHash)
        assertEquals(listOf(emptyList(), listOf("ship")), chain.map { it.appliedProposalIds })
    }

    @Test
    fun anUnsettledExchangeIsNeverRecordedAsADesktopEdit() {
        insert(recognised(ship))
        repository.transaction { observeSource("Tasks.md", tasks) }
        exchange(attempt(ticked("ship"), ship), tasks)
        assertEquals(listOf(base), source(base).unavailableHashes)
        restarted().recover()
        assertEquals(listOf(listOf("ship")), transformations(base).map { it.appliedProposalIds })
    }

    @Test
    fun disabledPublicationKeepsEditsPending() {
        insert(recognised(ship))
        val readOnly = ApplicationService(files, repository, PublicationService(files, vault, ConversionProperties()))
        assertEquals(ProposalApplication("ship", ProposalState.PENDING, emptyList()), readOnly.apply("ship").proposals.single())
        assertEquals(tasks, appliedTasks())
    }

    @Test
    fun earlierIsolatedCopyNeedsAFreshPreview() {
        insert(recognised(ship))
        DriverManager.getConnection("jdbc:sqlite:${directory.resolve("knowledge.db")}").use {
            it.createStatement().execute("INSERT INTO applications VALUES ('ship', 'request', 'ship', 'applied')")
        }
        assertEquals(ProposalApplication("ship", ProposalState.STALE, emptyList()), service.apply("ship").proposals.single())
        assertEquals(tasks, appliedTasks())
    }

    @Test
    fun deletedNoteIsNeverRecreated() {
        insert(recognised(ship))
        Files.delete(note)
        assertFailsWith<NotFoundException> { service.apply("ship") }
        assertFalse(Files.exists(note))
    }

    @Test
    fun keepingTheDesktopVersionDismissesTheEditWithoutAWrite() {
        val id = disputed()
        val key = fileKey()
        val receipt = service.resolve(id, decision("keep", ResolutionChoice.KEEP_CURRENT))
        assertEquals(ProposalApplication("test", ProposalState.DISMISSED, emptyList()), receipt.proposals.single())
        assertEquals(key, fileKey())
        assertEquals(receipt, restarted().resolve(id, decision("keep", ResolutionChoice.KEEP_CURRENT)))
        assertEquals(receipt.proposals, service.apply("test").proposals)
    }

    @Test
    fun applyingMineReplacesOnlyTheDisputedLine() {
        val id = disputed()
        val decision = decision("mine", ResolutionChoice.APPLY_MINE)
        val receipt = service.resolve(id, decision)
        assertEquals(ProposalApplication("test", ProposalState.APPLIED, listOf("test-stroke")), receipt.proposals.single())
        assertEquals(ticked("test") + "- [ ] review\n", appliedTasks())
        assertEquals(files.version("Tasks.md").hash, receipt.resultingSourceHash)
        Files.writeString(note, appliedTasks() + "later\n")
        repeat(20) { assertEquals(receipt, restarted().resolve(id, decision)) }
        assertEquals(ticked("test") + "- [ ] review\nlater\n", appliedTasks())
    }

    @Test
    fun aResolutionMovesInkWithItsProposal() {
        val id = disputed()
        val reviewed = files.version("Tasks.md").hash
        service.resolve(id, decision("mine", ResolutionChoice.APPLY_MINE))
        val step = repository.transaction { transformations("Tasks.md", setOf(reviewed), files.version("Tasks.md").hash) }.single()
        assertEquals(reviewed to listOf("test"), step.fromSourceHash to step.appliedProposalIds)
    }

    @Test
    fun editedTextStaysOnItsOwnLine() {
        service.resolve(disputed(), decision("edit", ResolutionChoice.EDIT, "- [x] verified"))
        assertEquals(tasks.replace("[ ] test", "[x] verified") + "- [ ] review\n", appliedTasks())
    }

    @Test
    fun aNoteChangedSinceReviewIsComparedAgain() {
        val id = disputed()
        val stale = decision("stale", ResolutionChoice.APPLY_MINE)
        val desktop = appliedTasks().replace("verify", "prove")
        Files.writeString(note, desktop)
        val refreshed = assertFailsWith<StaleReviewException> { service.resolve(id, stale) }.conflict
        assertEquals(listOf("- [ ] test\n", "- [ ] prove\n", "- [x] test\n"), refreshed.excerpts())
        assertEquals(files.version("Tasks.md").hash, refreshed.currentHash)
        assertEquals(desktop, appliedTasks())
        assertEquals(refreshed, service.conflict(id))
        assertEquals(
            ProposalState.APPLIED,
            service
                .resolve(id, decision("again", ResolutionChoice.APPLY_MINE))
                .proposals
                .single()
                .state,
        )
    }

    @Test
    fun oneRequestIdCarriesOneDecision() {
        val id = disputed()
        val keep = decision("request", ResolutionChoice.KEEP_CURRENT)
        service.resolve(id, keep)
        assertFailsWith<ConflictException> { service.resolve(id, keep.copy(choice = ResolutionChoice.APPLY_MINE)) }
        assertFailsWith<ConflictException> { service.resolve(id, keep.copy(requestId = "other")) }
        assertFailsWith<NotFoundException> { service.resolve("missing", keep) }
    }

    @Test
    fun aResolutionInterruptedAfterItsExchangeIsKept() {
        val id = disputed()
        val live = appliedTasks()
        val decision = decision("mine", ResolutionChoice.APPLY_MINE)
        val attempt = attempt(live.replace("[ ] verify", "[x] test"), test, live, StoredResolution(id, decision))
        exchange(attempt, live)
        restarted().recover()
        assertEquals(
            ProposalState.APPLIED,
            service
                .resolve(id, decision)
                .proposals
                .single()
                .state,
        )
        assertEquals(attempt.candidate, appliedTasks())
    }

    @Test
    fun aResolutionInterruptedBeforeItsExchangeCanRetry() {
        val id = disputed()
        val live = appliedTasks()
        val decision = decision("mine", ResolutionChoice.APPLY_MINE)
        attempt("never landed", test, live, StoredResolution(id, decision))
        restarted().recover()
        assertEquals(live, appliedTasks())
        service.resolve(id, decision)
        assertEquals(ticked("test") + "- [ ] review\n", appliedTasks())
    }

    @Test
    fun aDisplacedDesktopEditCanBeRestored() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        val desktop = tasks.replace("ship", "sail")
        Files.writeString(note, desktop)
        exchange(attempt, desktop)
        restarted().recover()
        val receipt = service.resolve(conflicts().single().conflictId, decision("mine", ResolutionChoice.APPLY_MINE))
        assertEquals(emptyList(), receipt.proposals)
        assertEquals(desktop, appliedTasks())
        assertEquals(
            ProposalState.APPLIED,
            service
                .apply("ship")
                .proposals
                .single()
                .state,
        )
    }

    @Test
    fun eachConflictLeavesOneCompanionThatStaysAsEdited() {
        val id = disputed()
        val companion = root.resolve("Tasks.conflict-$id.md")
        val text = Files.readString(companion)
        listOf("[[Tasks]]", "- [ ] verify\n", "- [x] test\n", "- [ ] test\n").forEach { assertTrue(it in text, it) }
        Files.writeString(companion, "my notes")
        repeat(20) { restarted().apply("test") }
        restarted().recover()
        assertEquals("my notes", Files.readString(companion))
        assertEquals(listOf(companion), companions())
        Files.delete(companion)
        restarted().recover()
        assertEquals(emptyList(), companions())
    }

    @Test
    fun conflictsAndDecisionsAnnounceTheirNote() =
        runBlocking {
            val hints = async(start = CoroutineStart.UNDISPATCHED) { service.changes.take(2).toList() }
            val id = disputed()
            service.apply("test")
            service.resolve(id, decision("keep", ResolutionChoice.KEEP_CURRENT))
            assertEquals(listOf("Tasks.md", "Tasks.md"), withTimeout(5_000) { hints.await() })
        }

    @Test
    fun aCompanionMissedByACrashIsWrittenAtStartup() {
        repository.transaction {
            insert("request", ConversionRequest("request", "Tasks.md", base, listOf(group(1))), listOf(Queued), tasks)
            openConflict(
                StoredConflict(
                    "22222222-2222-4222-8222-222222222222",
                    "request",
                    "Tasks.md",
                    tasks,
                    ticked("ship"),
                    tasks.replace("ship", "sail"),
                ),
            )
        }
        restarted().recover()
        assertEquals(1, companions().size)
    }

    @Test
    fun concurrentChoicesApplyExactlyOne() =
        runBlocking {
            insert(recognised(choice))
            val ids = listOf("test", "deploy")
            val receipts = List(8) { async(Dispatchers.IO) { service.apply(ids[it % 2]).proposals.single() } }.awaitAll()
            val winner =
                receipts
                    .filter { it.state == ProposalState.APPLIED }
                    .map { it.proposalId }
                    .distinct()
                    .single()
            receipts.forEach { assertEquals(if (it.proposalId == winner) ProposalState.APPLIED else ProposalState.SPENT, it.state) }
            assertEquals(ticked(winner), appliedTasks())
        }

    @Test
    fun supersededRecognitionWritesNothing() {
        insert(recognised(ship))
        insert(Queued, requestId = "newer", revision = 2)
        assertEquals(
            ProposalState.SUPERSEDED,
            service
                .apply("all")
                .proposals
                .single()
                .state,
        )
        assertEquals(tasks, appliedTasks())
    }

    @Test
    fun recognitionRecordedByTheWorkerIsApplicable() {
        insert(Queued)
        ConversionRepository(openDatabase(directory)).transaction { record("request", 0, recognised(ship)) }
        assertEquals(
            ProposalState.APPLIED,
            service
                .apply("all")
                .proposals
                .single()
                .state,
        )
    }

    @Test
    fun unknownIdIsNotFound() {
        assertFailsWith<NotFoundException> { service.apply("missing") }
    }

    private fun transformations(vararg origins: String) = source(*origins).transformations

    private fun source(vararg origins: String) =
        ConversionService(files, repository, RecognitionService(AiService(ai, emptyMap())))
            .source(SourceRequest("Tasks.md", origins.toList()))

    private fun restarted() = ApplicationService(files, ConversionRepository(openDatabase(directory)), publisher)

    private fun attempt(
        candidate: String,
        proposal: Proposal,
        expected: String = tasks,
        resolution: StoredResolution? = null,
    ) = StoredPublication(
        UUID.randomUUID().toString(),
        "request",
        "Tasks.md",
        expected,
        candidate,
        listOf(SelectedEdit(proposal.proposalId, proposal.proposalId)),
    ).also {
        repository.transaction {
            prepare(it)
            resolution?.let { decided -> recordResolution(decided.copy(publicationId = it.publicationId)) }
        }
    }

    /** A desktop rename of the `test` task disputes its tick. */
    private fun disputed(): String {
        insert(recognised(test))
        Files.writeString(note, tasks.replace("test", "verify") + "- [ ] review\n")
        return checkNotNull(
            service
                .apply("test")
                .proposals
                .single()
                .conflictId,
        )
    }

    private fun decision(
        requestId: String,
        choice: ResolutionChoice,
        edited: String? = null,
    ) = ConflictResolution(requestId, files.version("Tasks.md").hash, choice, edited)

    private fun MergeConflict.excerpts() = listOf(baseExcerpt, currentExcerpt, proposedExcerpt)

    private fun exchange(
        attempt: StoredPublication,
        live: String,
    ) = publisher.publish("Tasks.md", attempt.publicationId, live.encodeToByteArray(), attempt.candidate.encodeToByteArray())

    private fun conflicts() =
        DriverManager
            .getConnection("jdbc:sqlite:${directory.resolve("knowledge.db")}")
            .use { connection ->
                val rows = connection.createStatement().executeQuery("SELECT conflict_id FROM conflicts")
                generateSequence { if (rows.next()) rows.getString(1) else null }.toList()
            }.mapNotNull { repository.transaction { conflict(it) } }

    private fun companions() = Files.list(root).use { files -> files.filter { "conflict-" in it.fileName.toString() }.toList() }

    private fun fileKey() = Files.readAttributes(note, BasicFileAttributes::class.java).fileKey()

    private fun recognised(vararg edits: ReviewableEdit) = Recognised("all", edits.toList(), emptyList())

    private fun tick(label: String): Proposal {
        val box = tasks.indexOf("[ ] $label")
        val splices = listOf(Splice(box, box + 3, "[x]"))
        return Proposal(
            label,
            base,
            listOf("$label-stroke"),
            splices,
            sha256(applySplices(tasks, splices).encodeToByteArray()),
            emptyList(),
        )
    }

    private fun ticked(vararg labels: String) = labels.fold(tasks) { note, label -> note.replace("[ ] $label", "[x] $label") }

    private fun insert(
        outcome: GroupOutcome,
        requestId: String = "request",
        revision: Long = 1,
    ) = ConversionRepository(openDatabase(directory)).transaction {
        insert(requestId, ConversionRequest(requestId, "Tasks.md", base, listOf(group(revision))), listOf(outcome), tasks)
    }

    private fun group(revision: Long) =
        InkGroup(
            "ink",
            revision,
            emptyList(),
            listOf(Stroke("stroke", listOf(PenSample(0.0, 0.0, 0, 0.5)))),
            CaptureFrame(ContentRect(0.0, 0.0, 1.0, 1.0), 1.0, PngImage("ink"), PngImage("page")),
        )

    private fun appliedTasks() = Files.readString(note)
}
