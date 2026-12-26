package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.OffsetSplice
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Splice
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
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse

class ApplicationServiceTest : ApplicationFixture() {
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
    fun disabledPublicationKeepsEditsPending() {
        insert(recognised(ship))
        val readOnly = restarted(PublicationService(files, vault, ConversionProperties()))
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
}
