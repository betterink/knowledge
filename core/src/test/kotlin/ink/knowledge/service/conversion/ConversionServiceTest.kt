package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.Choice
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupCompletion
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.PreviewHunk
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.ProposalConfirmation
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.Route
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.applySplices
import ink.knowledge.util.conversion.ruleRoute
import ink.knowledge.util.execute
import ink.knowledge.util.factory.VaultFactory
import ink.knowledge.util.hash.sha256
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.take
import kotlinx.coroutines.flow.toList
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds

class ConversionServiceTest {
    private val week = "Ship **Friday**, review Friday.\n"
    private val todo = "- [ ] Buy milk\n"
    private val tasks = "- [ ] ship\n- [ ] test\n"
    private val shipped = "- [x] ship\n- [ ] test\n"
    private val tested = "- [ ] ship\n- [x] test\n"
    private val root =
        VaultFactory.create().also {
            Files.writeString(it.resolve("Week.md"), week)
            Files.writeString(it.resolve("Todo.md"), todo)
            Files.writeString(it.resolve("Tasks.md"), tasks)
        }
    private val files = FileService(VaultFactory.properties(root))
    private val directory = Files.createTempDirectory("conversions")
    private val applied = Files.createTempDirectory("applied")
    private val service = ConversionService(files, ConversionRepository(openDatabase(directory)), ConversionProperties(applied.toString()))
    private val group =
        InkGroup(
            groupId = "ink",
            revision = 1,
            candidates = emptyList(),
            strokes = listOf(Stroke("stroke", listOf(PenSample(0.0, 0.0, 0, 0.5)))),
            capture = CaptureFrame(ContentRect(0.0, 0.0, 1.0, 1.0), 1.0, PngImage("ink"), PngImage("page")),
        )
    private val request = ConversionRequest("request", "Home.md", files.version("Home.md").hash, listOf(group))
    private val box = TargetCandidate("box", "task", TargetKind.TASK_BOX, 2, 5, "[ ]", listOf(ContentRect(10.0, 10.0, 20.0, 20.0)))
    private val tick =
        group.copy(
            groupId = "tick",
            candidates = listOf(box),
            strokes = listOf(Stroke("s1", listOf(13 to 19, 18 to 25, 27 to 13).map { (x, y) -> PenSample(x * 1.0, y * 1.0, 0, 1.0) })),
        )
    private val tickRequest = ConversionRequest("tick", "Todo.md", files.version("Todo.md").hash, listOf(tick))

    @Test
    fun concurrentRetriesReturnOnePollableJob() =
        runBlocking {
            val jobs = List(8) { async(Dispatchers.IO) { service.submit(request) } }.awaitAll()
            val job = jobs.distinct().single()
            assertEquals(listOf(Queued), job.outcomes())
            assertEquals(job, service.status(job.jobId))
        }

    @Test
    fun rejectsReuseOfRequestIdForDifferentPayload() {
        service.submit(request)
        assertFailsWith<ConflictException> { service.submit(request.copy(actions = listOf(group.copy(revision = 2)))) }
    }

    @Test
    fun rejectsRequeueOfSameGroupRevision() {
        service.submit(request)
        assertFailsWith<ConflictException> { service.submit(request.copy(requestId = "retry")) }
    }

    @Test
    fun newerRevisionsSupersedeOnlyTheirOwnGroup() {
        val independent = group.copy(groupId = "independent")
        val original = service.submit(request.copy(actions = listOf(group, independent)))
        val newer = service.submit(request.copy(requestId = "newer", actions = listOf(group.copy(revision = 3))))
        val late = service.submit(request.copy(requestId = "late", actions = listOf(group.copy(revision = 2))))

        assertEquals(listOf(Superseded, Queued), service.status(original.jobId).outcomes())
        assertEquals(listOf(Queued), service.status(newer.jobId).outcomes())
        assertEquals(listOf(Superseded), late.outcomes())
    }

    @Test
    fun explicitDeleteProposesRemovingOnlyTheSelectedFriday() {
        val job = service.submit(fridayDelete)
        val proposal = assertIs<Proposal>(job.outcomes().single())
        assertEquals(listOf(PreviewHunk(0, listOf(week), listOf("Ship, review Friday.\n"), proposal.hunks.single().blocks)), proposal.hunks)
        assertEquals(fridayDelete.baseSourceHash, proposal.baseSourceHash)
        assertEquals(emptyList(), proposal.strokeIds)
        assertEquals(job, service.status(job.jobId))
    }

    @Test
    fun supersededProposalReturnsNoActionableResult() {
        val original = service.submit(fridayDelete)
        service.submit(
            fridayDelete.copy(requestId = "newer", actions = fridayDelete.actions.map { (it as ExplicitCommand).copy(revision = 2) }),
        )
        assertEquals(listOf(Superseded), service.status(original.jobId).outcomes())
    }

    @Test
    fun repeatedRequestReturnsTheSameProposalId() {
        val first = assertIs<Proposal>(service.submit(fridayDelete).outcomes().single())
        val retry = assertIs<Proposal>(service.submit(fridayDelete).outcomes().single())
        val restarted = assertIs<Proposal>(restarted().submit(fridayDelete).outcomes().single())
        assertEquals(first.proposalId, retry.proposalId)
        assertEquals(first.proposalId, restarted.proposalId)
    }

    @Test
    fun jobSurvivesRestart() {
        val job = service.submit(fridayDelete)
        assertIs<Proposal>(job.outcomes().single())
        assertEquals(job, restarted().status(job.jobId))
    }

    @Test
    fun requestIdKeepsItsJobAcrossRestart() {
        val job = service.submit(fridayDelete)
        val restarted = restarted()
        assertEquals(job, restarted.submit(fridayDelete))
        assertFailsWith<ConflictException> {
            restarted.submit(fridayDelete.copy(actions = fridayDelete.actions.map { (it as ExplicitCommand).copy(revision = 2) }))
        }
    }

    @Test
    fun supersessionSurvivesRestart() {
        val original = service.submit(request)
        val newer = request.copy(requestId = "newer", actions = listOf(group.copy(revision = 2)))
        service.submit(newer)
        val restarted = restarted()
        assertEquals(listOf(Superseded), restarted.status(original.jobId).outcomes())
        assertFailsWith<ConflictException> { restarted.submit(newer.copy(requestId = "retry")) }
    }

    @Test
    fun compileFailureRejectsOnlyItsGroup() {
        val start = files.read("Home.md").decodeToString().indexOf("Home Page")
        val heading = TargetCandidate("heading", "heading", TargetKind.RANGE, start, start + 9, "Home Page", emptyList())
        val inside = TargetCandidate("inside", "heading", TargetKind.GAP, start + 4, start + 4, "", emptyList())
        val move = ExplicitCommand("move", 1, listOf(heading, inside), MoveRange("heading", "inside"))
        val delete = move.copy(groupId = "delete", command = DeleteRange("heading"))
        val (rejected, proposed, queued) = service.submit(request.copy(actions = listOf(move, delete, group))).outcomes()
        assertEquals(Rejected(RejectionReason.INCOMPATIBLE_OPERATION), rejected)
        assertIs<Proposal>(proposed)
        assertEquals(Queued, queued)
    }

    @Test
    fun queuedTickIsRecordedOnceAsAToggleProposalWithItsRoute() {
        val job = service.submit(tickRequest)
        assertEquals(listOf(Queued), job.outcomes())
        assertTrue(runBlocking { service.routeNext() })
        val proposal = assertIs<Proposal>(service.status(job.jobId).outcomes().single())
        assertEquals("- [x] Buy milk\n", applySplices(todo, proposal.splices))
        assertEquals(listOf("s1"), proposal.strokeIds)
        assertFalse(runBlocking { service.routeNext() })
        assertEquals(service.status(job.jobId), restarted().status(job.jobId))
        assertEquals("rule", stored(job.jobId, "route"))
    }

    @Test
    fun inkNoRouteAnswersIsUnresolvedWithItsStrokes() {
        val job = service.submit(request)
        assertTrue(runBlocking { service.routeNext() })
        assertEquals(listOf(Unresolved(listOf("stroke"))), service.status(job.jobId).outcomes())
        assertEquals(null, stored(job.jobId, "route"))
    }

    @Test
    fun groupSupersededWhileQueuedIsNeverRouted() {
        val calls = mutableListOf<Long>()
        val counting =
            withRoutes(
                Route("count") {
                    calls += it.revision
                    emptyList()
                },
            )
        val original = counting.submit(request)
        counting.submit(request.copy(requestId = "newer", actions = listOf(group.copy(revision = 2))))
        assertTrue(runBlocking { counting.routeNext() })
        assertFalse(runBlocking { counting.routeNext() })
        assertEquals(listOf(2L), calls)
        assertEquals(listOf(Superseded), counting.status(original.jobId).outcomes())
    }

    @Test
    fun resultForARevisionSupersededDuringRecognitionIsNotRecorded() {
        val other = restarted()
        val newer = request.copy(requestId = "newer", actions = listOf(group.copy(revision = 2)))
        val racing =
            withRoutes(
                Route("racing") {
                    if (it.revision == 1L) other.submit(newer)
                    emptyList()
                },
            )
        val original = racing.submit(request)
        assertTrue(runBlocking { racing.routeNext() })
        assertEquals(ApiJson.encodeToString<GroupOutcome>(Queued), stored(original.jobId, "outcome"))
        assertEquals(listOf(Superseded), racing.status(original.jobId).outcomes())
        assertTrue(runBlocking { racing.routeNext() })
        assertFalse(runBlocking { racing.routeNext() })
    }

    @Test
    fun routedProposalConfirmsIntoTheAppliedCopy() {
        val job = service.submit(tickRequest)
        assertTrue(runBlocking { service.routeNext() })
        val proposal = assertIs<Proposal>(service.status(job.jobId).outcomes().single())
        assertEquals(ProposalConfirmation(proposal.proposalId, ProposalState.APPLIED, listOf("s1")), service.confirm(proposal.proposalId))
        assertEquals("- [x] Buy milk\n", Files.readString(applied.resolve("Todo.md")))
        assertEquals(todo, Files.readString(root.resolve("Todo.md")))
    }

    @Test
    fun queuedGroupIsRoutedAfterRestart() {
        val job = service.submit(tickRequest)
        assertTrue(runBlocking { restarted().routeNext() })
        assertIs<Proposal>(service.status(job.jobId).outcomes().single())
    }

    @Test
    fun routedGroupCompilesAgainstTheSubmittedSource() {
        val job = service.submit(tickRequest)
        Files.writeString(root.resolve("Todo.md"), "changed\n")
        assertTrue(runBlocking { service.routeNext() })
        val proposal = assertIs<Proposal>(service.status(job.jobId).outcomes().single())
        assertEquals(tickRequest.baseSourceHash, proposal.baseSourceHash)
        assertEquals(listOf(todo), proposal.hunks.single().before)
    }

    @Test
    fun failingRouteLeavesItsGroupUnresolvedAndLaterGroupsRouted() {
        val failing = withRoutes(Route("failing") { if (it.groupId == "ink") error("route failed") else emptyList() }, ruleRoute)
        val broken = failing.submit(request)
        val ticked = failing.submit(tickRequest)
        assertTrue(runBlocking { failing.routeNext() })
        assertTrue(runBlocking { failing.routeNext() })
        assertEquals(listOf(Unresolved(listOf("stroke"))), failing.status(broken.jobId).outcomes())
        assertIs<Proposal>(failing.status(ticked.jobId).outcomes().single())
    }

    @Test
    fun routeTimeoutLeavesItsGroupUnresolvedAndTheWorkerRunning() =
        runBlocking {
            val slowRoute =
                Route("slow") {
                    if (it.groupId == "ink") withTimeout(1.milliseconds) { delay(1.seconds) }
                    emptyList()
                }
            val timingOut = withRoutes(slowRoute, ruleRoute)
            val worker = launch(Dispatchers.IO) { timingOut.run() }
            val completions = async(start = CoroutineStart.UNDISPATCHED) { timingOut.completions.take(2).toList() }
            val slow = timingOut.submit(request)
            val ticked = timingOut.submit(tickRequest)
            assertEquals(listOf(slow.jobId, ticked.jobId), withTimeout(5.seconds) { completions.await() }.map { it.jobId })
            assertEquals(listOf(Unresolved(listOf("stroke"))), timingOut.status(slow.jobId).outcomes())
            assertIs<Proposal>(timingOut.status(ticked.jobId).outcomes().single())
            worker.cancelAndJoin()
        }

    @Test
    fun runningWorkerRoutesSubmissionsAndPublishesCompletions() =
        runBlocking {
            val worker = launch(Dispatchers.IO) { service.run() }
            val completion = async(start = CoroutineStart.UNDISPATCHED) { service.completions.first() }
            val job = service.submit(tickRequest)
            assertEquals(GroupCompletion(job.jobId, "tick", 1), withTimeout(5.seconds) { completion.await() })
            assertIs<Proposal>(service.status(job.jobId).outcomes().single())
            worker.cancelAndJoin()
        }

    @Test
    fun unknownJobReturnsNotFound() {
        assertFailsWith<NotFoundException> { service.status("missing") }
    }

    @Test
    fun confirmedCheckboxTogglesOnlyTheAppliedCopy() {
        val proposal = proposalOf(service.submit(toggleShip()))
        val receipt = service.confirm(proposal.proposalId)
        assertEquals(ProposalConfirmation(proposal.proposalId, ProposalState.APPLIED, proposal.strokeIds), receipt)
        assertEquals(shipped, appliedTasks())
        assertEquals(tasks, files.read("Tasks.md").decodeToString())
    }

    @Test
    fun confirmRetriedAfterRestartReturnsTheSameReceipt() {
        val proposal = proposalOf(service.submit(toggleShip()))
        val receipt = service.confirm(proposal.proposalId)
        assertEquals(receipt, restarted().confirm(proposal.proposalId))
        assertEquals(shipped, appliedTasks())
    }

    @Test
    fun writeThatLandedBeforeTheReceiptIsNotRepeated() {
        val proposal = proposalOf(service.submit(toggleShip()))
        Files.writeString(applied.resolve("Tasks.md"), shipped)
        assertEquals(ProposalState.APPLIED, service.confirm(proposal.proposalId).state)
        assertEquals(shipped, appliedTasks())
    }

    @Test
    fun changedSourceIsStaleAndWritesNothing() {
        val proposal = proposalOf(service.submit(toggleShip()))
        Files.writeString(root.resolve("Tasks.md"), tasks + "- [ ] deploy\n")
        assertEquals(ProposalConfirmation(proposal.proposalId, ProposalState.STALE, emptyList()), service.confirm(proposal.proposalId))
        Files.writeString(root.resolve("Tasks.md"), tasks)
        assertEquals(ProposalState.STALE, service.confirm(proposal.proposalId).state)
        assertFalse(Files.exists(applied.resolve("Tasks.md")))
    }

    @Test
    fun confirmingAnotherChoiceAfterOneAppliedSpendsIt() {
        val (ship, test) = ambiguousChoices()
        assertEquals(ProposalConfirmation(ship.proposalId, ProposalState.APPLIED, listOf("ship-stroke")), service.confirm(ship.proposalId))
        assertEquals(ProposalConfirmation(test.proposalId, ProposalState.SPENT, emptyList()), service.confirm(test.proposalId))
        assertEquals(shipped, appliedTasks())
    }

    @Test
    fun concurrentChoiceConfirmsApplyExactlyOne() =
        runBlocking {
            val choices = ambiguousChoices().toList()
            val receipts = List(8) { async(Dispatchers.IO) { service.confirm(choices[it % 2].proposalId) } }.awaitAll()
            val winner =
                receipts
                    .filter { it.state == ProposalState.APPLIED }
                    .map { it.proposalId }
                    .distinct()
                    .single()
            receipts.forEach { assertEquals(if (it.proposalId == winner) ProposalState.APPLIED else ProposalState.SPENT, it.state) }
            assertEquals(if (winner == choices.first().proposalId) shipped else tested, appliedTasks())
        }

    @Test
    fun siblingWriteThatLandedBeforeACrashSpendsTheOtherChoice() {
        val (ship, test) = ambiguousChoices()
        Files.writeString(applied.resolve("Tasks.md"), shipped)
        assertEquals(ProposalState.SPENT, service.confirm(test.proposalId).state)
        assertEquals(ProposalConfirmation(ship.proposalId, ProposalState.APPLIED, listOf("ship-stroke")), service.confirm(ship.proposalId))
        assertEquals(shipped, appliedTasks())
    }

    @Test
    fun supersededProposalWritesNothing() {
        val original = proposalOf(service.submit(toggleShip()))
        service.submit(toggleShip(requestId = "newer", revision = 2))
        assertEquals(ProposalConfirmation(original.proposalId, ProposalState.SUPERSEDED, emptyList()), service.confirm(original.proposalId))
        assertFalse(Files.exists(applied.resolve("Tasks.md")))
    }

    private val fridayDelete =
        week.indexOf("Friday").let { start ->
            val friday = TargetCandidate("friday", "paragraph", TargetKind.WORD, start, start + 6, "Friday", emptyList())
            ConversionRequest(
                "friday",
                "Week.md",
                files.version("Week.md").hash,
                listOf(ExplicitCommand("delete", 1, listOf(friday), DeleteRange("friday"))),
            )
        }

    private fun toggleShip(
        requestId: String = "toggle",
        revision: Long = 1,
    ): ConversionRequest {
        val box = TargetCandidate("box", "task", TargetKind.TASK_BOX, 2, 5, "[ ]", emptyList())
        return ConversionRequest(
            requestId,
            "Tasks.md",
            files.version("Tasks.md").hash,
            listOf(ExplicitCommand("box", revision, listOf(box), ToggleTask("box"))),
        )
    }

    /** Inserts one Ambiguous result whose choices tick the ship or the test box. */
    private fun ambiguousChoices(): Pair<Proposal, Proposal> {
        val base = files.version("Tasks.md").hash

        fun tick(
            label: String,
            result: String,
        ): Proposal {
            val box = tasks.indexOf("[ ] $label")
            return Proposal(
                label,
                base,
                listOf("$label-stroke"),
                listOf(Splice(box, box + 3, "[x]")),
                sha256(result.encodeToByteArray()),
                emptyList(),
            )
        }

        val choices = tick("ship", shipped) to tick("test", tested)
        ConversionRepository(openDatabase(directory)).transaction {
            insert(
                "ambiguous",
                ConversionRequest("ambiguous", "Tasks.md", base, listOf(group.copy(groupId = "pick"))),
                listOf(Ambiguous(listOf(Choice("ship", choices.first), Choice("test", choices.second)))),
                tasks,
            )
        }
        return choices
    }

    private fun appliedTasks() = Files.readString(applied.resolve("Tasks.md"))

    private fun proposalOf(job: ConversionJob) = assertIs<Proposal>(job.outcomes().single())

    private fun restarted() =
        ConversionService(files, ConversionRepository(openDatabase(directory)), ConversionProperties(applied.toString()))

    private fun withRoutes(vararg routes: Route) =
        ConversionService(files, ConversionRepository(openDatabase(directory)), ConversionProperties(applied.toString()), routes.toList())

    private fun stored(
        jobId: String,
        column: String,
    ): String? =
        openDatabase(directory).connection.use { connection ->
            connection.execute("SELECT $column FROM conversion_groups WHERE job_id = ?", jobId) {
                executeQuery().use { rows -> rows.takeIf { it.next() }?.getString(1) }
            }
        }

    private fun ConversionJob.outcomes() = groups.map { it.outcome }
}
