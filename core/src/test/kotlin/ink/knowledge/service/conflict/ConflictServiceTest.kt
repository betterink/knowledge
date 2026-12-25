package ink.knowledge.service.conflict

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.exceptions.StaleReviewException
import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.models.conflict.MergeConflict
import ink.knowledge.models.conflict.ResolutionChoice
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conflict.StoredResolution
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.repository.vault.SourceRevisions
import ink.knowledge.util.factory.ApplicationFixture
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.take
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertTrue

class ConflictServiceTest : ApplicationFixture() {
    private val resolver = ConflictService(files, repository, publications, conflicts, journal)

    @Test
    fun keepingTheDesktopVersionDismissesTheEditWithoutAWrite() {
        val id = disputed()
        val key = fileKey()
        val receipt = resolver.resolve(id, decision("keep", ResolutionChoice.KEEP_CURRENT))
        assertEquals(ProposalApplication("test", ProposalState.DISMISSED, emptyList()), receipt.proposals.single())
        assertEquals(key, fileKey())
        assertEquals(receipt, resolver().resolve(id, decision("keep", ResolutionChoice.KEEP_CURRENT)))
        assertEquals(receipt.proposals, service.apply("test").proposals)
    }

    @Test
    fun applyingMineReplacesOnlyTheDisputedLine() {
        val id = disputed()
        val decision = decision("mine", ResolutionChoice.APPLY_MINE)
        val receipt = resolver.resolve(id, decision)
        assertEquals(ProposalApplication("test", ProposalState.APPLIED, listOf("test-stroke")), receipt.proposals.single())
        assertEquals(ticked("test") + "- [ ] review\n", appliedTasks())
        assertEquals(files.version("Tasks.md").hash, receipt.resultingSourceHash)
        Files.writeString(note, appliedTasks() + "later\n")
        repeat(20) { assertEquals(receipt, resolver().resolve(id, decision)) }
        assertEquals(ticked("test") + "- [ ] review\nlater\n", appliedTasks())
    }

    @Test
    fun aResolutionMovesInkWithItsProposal() {
        val id = disputed()
        val reviewed = files.version("Tasks.md").hash
        resolver.resolve(id, decision("mine", ResolutionChoice.APPLY_MINE))
        val step =
            repository
                .transaction {
                    SourceRevisions.transformations(
                        "Tasks.md",
                        setOf(reviewed),
                        files.version("Tasks.md").hash,
                    )
                }.single()
        assertEquals(reviewed to listOf("test"), step.fromSourceHash to step.appliedProposalIds)
    }

    @Test
    fun editedTextStaysOnItsOwnLine() {
        resolver.resolve(disputed(), decision("edit", ResolutionChoice.EDIT, "- [x] verified"))
        assertEquals(tasks.replace("[ ] test", "[x] verified") + "- [ ] review\n", appliedTasks())
    }

    @Test
    fun aNoteChangedSinceReviewIsComparedAgain() {
        val id = disputed()
        val stale = decision("stale", ResolutionChoice.APPLY_MINE)
        val desktop = appliedTasks().replace("verify", "prove")
        Files.writeString(note, desktop)
        val refreshed = assertFailsWith<StaleReviewException> { resolver.resolve(id, stale) }.conflict
        assertEquals(listOf("- [ ] test\n", "- [ ] prove\n", "- [x] test\n"), refreshed.excerpts())
        assertEquals(files.version("Tasks.md").hash, refreshed.currentHash)
        assertEquals(desktop, appliedTasks())
        assertEquals(refreshed, resolver.compare(id))
        assertEquals(
            ProposalState.APPLIED,
            resolver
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
        resolver.resolve(id, keep)
        assertFailsWith<ConflictException> { resolver.resolve(id, keep.copy(choice = ResolutionChoice.APPLY_MINE)) }
        assertFailsWith<ConflictException> { resolver.resolve(id, keep.copy(requestId = "other")) }
        assertFailsWith<NotFoundException> { resolver.resolve("missing", keep) }
    }

    @Test
    fun aResolutionInterruptedAfterItsExchangeIsKept() {
        val id = disputed()
        val live = appliedTasks()
        val decision = decision("mine", ResolutionChoice.APPLY_MINE)
        val attempt = attempt(live.replace("[ ] verify", "[x] test"), test, live, StoredResolution(id, decision))
        exchange(attempt, live)
        recover()
        assertEquals(
            ProposalState.APPLIED,
            resolver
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
        recover()
        assertEquals(live, appliedTasks())
        resolver.resolve(id, decision)
        assertEquals(ticked("test") + "- [ ] review\n", appliedTasks())
    }

    @Test
    fun aDisplacedDesktopEditCanBeRestored() {
        insert(recognised(ship))
        val attempt = attempt(ticked("ship"), ship)
        val desktop = tasks.replace("ship", "sail")
        Files.writeString(note, desktop)
        exchange(attempt, desktop)
        recover()
        val receipt = resolver.resolve(recorded().single().conflictId, decision("mine", ResolutionChoice.APPLY_MINE))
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
        recover()
        assertEquals("my notes", Files.readString(companion))
        assertEquals(listOf(companion), companions())
        Files.delete(companion)
        recover()
        assertEquals(emptyList(), companions())
    }

    @Test
    fun conflictsAndDecisionsAnnounceTheirNote() =
        runBlocking {
            val hints = async(start = CoroutineStart.UNDISPATCHED) { journal.changes.take(2).toList() }
            val id = disputed()
            service.apply("test")
            resolver.resolve(id, decision("keep", ResolutionChoice.KEEP_CURRENT))
            assertEquals(listOf("Tasks.md", "Tasks.md"), withTimeout(5_000) { hints.await() })
        }

    @Test
    fun aCompanionMissedByACrashIsWrittenAtStartup() {
        insert(recognised(ship))
        val id = "22222222-2222-4222-8222-222222222222"
        conflicts.open(StoredConflict(id, "request", "Tasks.md", tasks, ticked("ship"), tasks.replace("ship", "sail")))
        recover()
        assertEquals(1, companions().size)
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

    private fun resolver() =
        openDatabase(directory).let {
            ConflictService(files, ConversionRepository(it), PublicationRepository(it), ConflictRepository(it), journal(it, publisher))
        }
}
