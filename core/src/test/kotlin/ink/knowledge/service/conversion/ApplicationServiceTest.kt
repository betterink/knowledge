package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.Choice
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.ReviewableEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.runBlocking
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse

class ApplicationServiceTest {
    private val tasks = "- [ ] ship\n- [ ] test\n- [ ] deploy\n"
    private val root = VaultFactory.create().also { Files.writeString(it.resolve("Tasks.md"), tasks) }
    private val files = FileService(VaultFactory.properties(root))
    private val directory = Files.createTempDirectory("conversions")
    private val applied = Files.createTempDirectory("applied")
    private val service = restarted()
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
        assertEquals(ApplicationReceipt("all", expected), receipt)
        assertEquals(ticked("ship"), appliedTasks())
        assertEquals(tasks, files.read("Tasks.md").decodeToString())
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
        assertFalse(Files.exists(applied.resolve("Tasks.md")))
    }

    @Test
    fun retryAfterRestartReturnsTheSameReceipt() {
        insert(recognised(ship))
        val receipt = service.apply("ship")
        assertEquals(receipt, restarted().apply("ship"))
        assertEquals(ticked("ship"), appliedTasks())
    }

    @Test
    fun writeThatLandedBeforeTheReceiptIsNotRepeated() {
        insert(recognised(ship, test))
        Files.writeString(applied.resolve("Tasks.md"), ticked("ship", "test"))
        assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), service.apply("all").proposals.map { it.state })
        assertEquals(ticked("ship", "test"), appliedTasks())
    }

    @Test
    fun siblingWriteThatLandedBeforeACrashSpendsTheOtherChoice() {
        insert(recognised(choice))
        Files.writeString(applied.resolve("Tasks.md"), ticked("test"))
        assertEquals(
            ProposalState.SPENT,
            service
                .apply("deploy")
                .proposals
                .single()
                .state,
        )
        assertEquals(
            ProposalState.APPLIED,
            service
                .apply("test")
                .proposals
                .single()
                .state,
        )
        assertEquals(ticked("test"), appliedTasks())
    }

    @Test
    fun changedSourceIsStaleAndWritesNothing() {
        insert(recognised(ship))
        Files.writeString(root.resolve("Tasks.md"), "$tasks- [ ] review\n")
        assertEquals(ProposalApplication("ship", ProposalState.STALE, emptyList()), service.apply("ship").proposals.single())
        Files.writeString(root.resolve("Tasks.md"), tasks)
        assertEquals(
            ProposalState.STALE,
            service
                .apply("ship")
                .proposals
                .single()
                .state,
        )
        assertFalse(Files.exists(applied.resolve("Tasks.md")))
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
        assertFalse(Files.exists(applied.resolve("Tasks.md")))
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

    private fun restarted() =
        ApplicationService(files, ConversionRepository(openDatabase(directory)), ConversionProperties(applied.toString()))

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

    private fun appliedTasks() = Files.readString(applied.resolve("Tasks.md"))
}
