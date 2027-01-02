package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ApplyRequest
import ink.knowledge.models.conversion.OffsetSplice
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.vault.SourceRevisions
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conversion.application.Leaf
import ink.knowledge.util.conversion.application.publishedSplices
import ink.knowledge.util.factory.ApplicationFixture
import ink.knowledge.util.hash.sha256
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.runBlocking
import java.nio.file.Files
import java.sql.DriverManager
import java.util.UUID
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse

class ApplicationServiceTest : ApplicationFixture() {
    private val word = edit("word", Splice(6, 10, "sail"))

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
        recover()
        val receipt = service.apply("ship")
        assertEquals(ProposalState.APPLIED, receipt.proposals.single().state)
        assertEquals(sha256(ticked("ship").encodeToByteArray()), receipt.resultingSourceHash)
        assertEquals(desktop, appliedTasks())
    }

    @Test
    fun preparedAttemptWithoutAnExchangeIsAbandonedAndRetried() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        recover()
        assertEquals(PublicationState.ABANDONED, publications.publication(attempt.publicationId)?.state)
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
        recover()
        val conflict = recorded().single()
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
        assertEquals(receipt.proposals.last().conflictId, recorded().single().conflictId)
        assertEquals(receipt, restarted().apply("all"))
        assertEquals(1, recorded().size)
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
        repository.transaction { SourceRevisions.observe("Tasks.md", tasks) }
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
        recover()
        val chain = transformations(base)
        assertEquals(sha256(desktop.encodeToByteArray()), chain.first().toSourceHash)
        assertEquals(listOf(emptyList(), listOf("ship")), chain.map { it.appliedProposalIds })
    }

    @Test
    fun anUnsettledExchangeIsNeverRecordedAsADesktopEdit() {
        insert(recognised(ship))
        repository.transaction { SourceRevisions.observe("Tasks.md", tasks) }
        exchange(attempt(ticked("ship"), ship), tasks)
        assertEquals(listOf(base), changes(base).unavailableHashes)
        recover()
        assertEquals(listOf(listOf("ship")), transformations(base).map { it.appliedProposalIds })
    }

    @Test
    fun aReadOnlyVaultKeepsEditsPending() {
        insert(recognised(ship))
        val readOnly = restarted(PublicationService(files, vault.copy(excluded = emptySet())))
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

    @Test
    fun aListLandsEditsOfTwoJobsInOneWrite() {
        insert(ship, "first")
        insert(test, "second")
        val receipt = service.apply(list("test", "ship"))
        val expected =
            listOf(
                ProposalApplication("test", ProposalState.APPLIED, listOf("test-stroke")),
                ProposalApplication("ship", ProposalState.APPLIED, listOf("ship-stroke")),
            )
        assertEquals(ApplicationReceipt("list", expected, files.version("Tasks.md").hash), receipt)
        assertEquals(ticked("ship", "test"), appliedTasks())
        val write = transformations(base).single()
        assertEquals(setOf("ship", "test"), write.appliedProposalIds.toSet())
        assertEquals(listOf("ship", "test").map { tasks.indexOf("[ ] $it") }, write.splices.map { it.start })
        assertEquals(expected, listOf("test", "ship").map { service.apply(it).proposals.single() })
    }

    @Test
    fun aConflictingProposalNeverStopsTheRestOfItsList() {
        insert(ship, "first")
        insert(recognised(test), "second")
        insert(deploy, "third")
        Files.writeString(note, tasks.replace("test", "verify"))
        val receipt = service.apply(list("ship", "test", "deploy"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.CONFLICT, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals(ticked("ship", "deploy").replace("test", "verify"), appliedTasks())
        assertEquals(files.version("Tasks.md").hash, receipt.resultingSourceHash)
        val conflict = recorded().single()
        assertEquals(receipt.proposals[1].conflictId to "second", conflict.conflictId to conflict.jobId)
    }

    @Test
    fun aSupersededProposalNeverStopsTheRestOfItsList() {
        insert(ship, "older")
        insert(test, "newer", revision = 2)
        val receipt = service.apply(list("ship", "test"))
        assertEquals(listOf(ProposalState.SUPERSEDED, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals(ticked("test"), appliedTasks())
    }

    @Test
    fun aListReportsEditsThatLandedEarlier() {
        insert(recognised(ship, choice))
        service.apply("ship")
        service.apply("deploy")
        val key = fileKey()
        val landed = service.apply(list("ship", "test"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.SPENT), landed.proposals.map { it.state })
        assertEquals(files.version("Tasks.md").hash, landed.resultingSourceHash)
        assertEquals(key, fileKey())
    }

    @Test
    fun aListMixesEarlierAndNewEdits() {
        insert(ship, "first")
        insert(test, "second")
        service.apply("ship")
        val receipt = service.apply(list("ship", "test"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals(files.version("Tasks.md").hash, receipt.resultingSourceHash)
        assertEquals(ticked("ship", "test"), appliedTasks())
    }

    @Test
    fun aRepeatedListReturnsItsReceiptWithoutAWrite() {
        insert(ship, "first")
        insert(test, "second")
        val receipt = service.apply(list("ship", "test"))
        val desktop = tasks + "- [ ] review\n"
        Files.writeString(note, desktop)
        repeat(3) { assertEquals(receipt, restarted().apply(list("ship", "test"))) }
        assertEquals(desktop, appliedTasks())
    }

    @Test
    fun aRequestIdNamesOneList() {
        insert(recognised(ship, test))
        service.apply(list("ship"))
        listOf(list("test"), list("ship", "test")).forEach { assertFailsWith<ConflictException> { service.apply(it) } }
        assertEquals(ticked("ship"), appliedTasks())
    }

    @Test
    fun aMalformedListIsRefusedWhole() {
        insert(recognised(ship, choice))
        listOf(
            list(),
            list("ship", requestId = " "),
            list("ship", "ship"),
            list("ship", "test", "deploy"),
            list("ship", notePath = "Home.md"),
        ).forEach { assertFailsWith<IllegalArgumentException> { service.apply(it) } }
        listOf("missing", "choice", "all").forEach { assertFailsWith<NotFoundException> { service.apply(list("ship", it)) } }
        assertEquals(tasks, appliedTasks())
        assertEquals(
            ProposalState.APPLIED,
            service
                .apply(list("ship"))
                .proposals
                .single()
                .state,
        )
    }

    @Test
    fun aListTheVaultRefusedCanRetry() {
        insert(ship)
        val readOnly = restarted(PublicationService(files, vault.copy(excluded = emptySet())))
        val refused = ApplicationReceipt("list", listOf(ProposalApplication("ship", ProposalState.PENDING, emptyList())))
        assertEquals(refused, readOnly.apply(list("ship")))
        val landed = ProposalApplication("ship", ProposalState.APPLIED, listOf("ship-stroke"))
        assertEquals(landed, service.apply(list("ship")).proposals.single())
    }

    @Test
    fun aListInterruptedAfterItsWriteNeverWritesAgain() {
        insert(ship, "first")
        insert(test, "second")
        val edits = listOf(ship, test).map { SelectedEdit(it.proposalId, it.proposalId) }
        val written = StoredPublication(UUID.randomUUID().toString(), "first", "Tasks.md", tasks, ticked("ship", "test"), edits)
        publications.prepare(written)
        exchange(written, tasks)
        val key = fileKey()
        val receipt = service.apply(list("ship", "test"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals(key, fileKey())
        assertEquals(listOf("first", "second"), listOf("first", "second").filter { publications.receipts(it).single().landed })
    }

    @Test
    fun aDeletionTwoJobsShareLandsOnce() {
        val delete = Splice(0, 11, "")
        insert(ship.copy(proposalId = "delete", splices = listOf(delete)), "first")
        insert(ship.copy(proposalId = "move", splices = listOf(delete, Splice(tasks.length, tasks.length, "- [ ] ship\n"))), "second")
        val receipt = service.apply(list("delete", "move"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals("- [ ] test\n- [ ] deploy\n- [ ] ship\n", appliedTasks())
    }

    @Test
    fun aListLandsEditsOfTwoJobsOnOneLineInOneWrite() {
        insert(ship, "first")
        insert(word, "second")
        val receipt = service.apply(list("ship", "word"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals("- [x] sail\n- [ ] test\n- [ ] deploy\n", appliedTasks())
        val write = transformations(base).single()
        assertEquals(listOf("ship", "word"), write.appliedProposalIds)
        assertEquals(listOf(OffsetSplice(2, 5, 3), OffsetSplice(6, 10, 4)), write.splices)
    }

    @Test
    fun separateRequestsLandEditsOfTwoJobsOnOneLine() {
        insert(ship, "first")
        insert(word, "second")
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), listOf("word", "ship").map(::applied))
        assertEquals("- [x] sail\n- [ ] test\n- [ ] deploy\n", appliedTasks())
        assertEquals(listOf(OffsetSplice(2, 5, 3)), transformations(base).last().splices)
    }

    @Test
    fun jobsCapturedBeforeAndAfterAWriteShareItsLine() {
        insert(edit("today", Splice(10, 10, " today")), "first")
        insert(word, "second")
        service.apply("today")
        Files.writeString(note, "# Now\n" + appliedTasks())
        insert(edit("tick", Splice(8, 11, "[x]")), "third", source = appliedTasks())
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), listOf("tick", "word").map(::applied))
        assertEquals("# Now\n- [x] sail today\n- [ ] test\n- [ ] deploy\n", appliedTasks())
    }

    @Test
    fun linesOfTwoJobsAtOneOffsetLandInAnyOrder() {
        val lines = listOf("one", "two", "three").map { edit(it, Splice(tasks.length, tasks.length, "\n$it\n")) }
        insert(recognised(lines[0], lines[1].copy(position = 1)), "first")
        insert(lines[2], "second")
        assertEquals(List(3) { ProposalState.APPLIED }, listOf("one", "three", "two").map(::applied))
        assertEquals("$tasks\none\n\nthree\n\ntwo\n", appliedTasks())
    }

    @Test
    fun aLaterRequestHoldsAnOverlapAndAcknowledgesARepeat() {
        insert(ship, "first")
        insert(edit("rewrite", Splice(2, 10, "row")), "second")
        insert(edit("again", *ship.splices.toTypedArray()), "third")
        service.apply("ship")
        val key = fileKey()
        val receipt = service.apply(list("rewrite", "again"))
        assertEquals(listOf(ProposalState.CONFLICT, ProposalState.APPLIED), receipt.proposals.map { it.state })
        assertEquals(key, fileKey())
        assertEquals("second", recorded().single().jobId)
    }

    @Test
    fun aDesktopChangeOnASharedLineHoldsTheOtherJobsEdit() {
        insert(ship, "first")
        insert(word, "second")
        service.apply("ship")
        val desktop = ticked("ship").replace("ship", "ship today")
        Files.writeString(note, desktop)
        assertEquals(ProposalState.CONFLICT, applied("word"))
        assertEquals(desktop, appliedTasks())
        assertEquals(ticked("ship") to desktop, recorded().single().let { it.base to it.observed })
    }

    @Test
    fun aChangeTheDesktopMadeIsNeverTakenForAnotherJobsEdit() {
        insert(ship, "first")
        insert(word, "second")
        Files.writeString(note, ticked("ship"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.CONFLICT), listOf("ship", "word").map(::applied))
        assertEquals(ticked("ship"), appliedTasks())
    }

    @Test
    fun anEditTheDesktopUndidNeverHoldsAnotherJobsEdit() {
        insert(ship, "first")
        insert(word, "second")
        service.apply("ship")
        Files.writeString(note, tasks)
        transformations()
        assertEquals(ProposalState.APPLIED, applied("word"))
        assertEquals(tasks.replace("ship", "sail"), appliedTasks())
    }

    private fun edit(
        id: String,
        vararg splices: Splice,
    ) = ship.copy(proposalId = id, strokeIds = listOf("$id-stroke"), splices = splices.toList())

    private fun applied(id: String) =
        service
            .apply(id)
            .proposals
            .single()
            .state

    private fun list(
        vararg proposalIds: String,
        requestId: String = "list",
        notePath: String = "Tasks.md",
    ) = ApplyRequest(requestId, notePath, proposalIds.toList())
}
