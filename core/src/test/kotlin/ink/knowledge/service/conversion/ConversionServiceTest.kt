package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.AiException
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.ApiJson
import ink.knowledge.models.ai.AiBackend
import ink.knowledge.models.ai.OutputSchema
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.Choice
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.Explained
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupCompletion
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Merged
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.PreviewHunk
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.ProposalConfirmation
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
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
import ink.knowledge.service.ai.AiService
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.markdown.applySplices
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
    private val service = answering()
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
    private val none = """{"edits":[]}"""
    private val toggle = reading("toggle_task", "tick", "box", "", "s1" to "MARK")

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
    fun queuedTickIsRecordedOnceAsAToggleProposal() {
        val job = service.submit(tickRequest)
        assertEquals(listOf(Queued), job.outcomes())
        assertTrue(runBlocking { service.recognizeNext() })
        val proposal = service.status(job.jobId).proposal()
        assertEquals("- [x] Buy milk\n", applySplices(todo, proposal.splices))
        assertEquals(listOf("s1"), proposal.strokeIds)
        assertFalse(runBlocking { service.recognizeNext() })
        assertEquals(service.status(job.jobId), restarted().status(job.jobId))
        assertEquals("joint", stored(job.jobId, "route"))
    }

    @Test
    fun inkTheModelLeavesAloneIsUnresolvedWithItsStrokes() {
        val job = service.submit(request)
        assertTrue(runBlocking { service.recognizeNext() })
        assertEquals(listOf(Unresolved(listOf("stroke"))), service.status(job.jobId).outcomes())
        assertEquals("joint", stored(job.jobId, "route"))
    }

    @Test
    fun groupSupersededWhileQueuedIsNeverRecognized() {
        val calls = mutableListOf<List<String>>()
        val counting =
            answering {
                calls += it
                none
            }
        val original = counting.submit(request)
        counting.submit(request.copy(requestId = "newer", actions = listOf(group.copy(revision = 2))))
        assertTrue(runBlocking { counting.recognizeNext() })
        assertFalse(runBlocking { counting.recognizeNext() })
        assertEquals(listOf(listOf("ink")), calls)
        assertEquals(listOf(Superseded), counting.status(original.jobId).outcomes())
    }

    @Test
    fun resultForARevisionSupersededDuringRecognitionIsNotRecorded() {
        val other = restarted()
        val newer = request.copy(requestId = "newer", actions = listOf(group.copy(revision = 2)))
        val calls = mutableListOf<List<String>>()
        val racing =
            answering {
                if (calls.isEmpty()) other.submit(newer)
                calls += it
                none
            }
        val original = racing.submit(request)
        assertTrue(runBlocking { racing.recognizeNext() })
        assertEquals(ApiJson.encodeToString<GroupOutcome>(Queued), stored(original.jobId, "outcome"))
        assertEquals(listOf(Superseded), racing.status(original.jobId).outcomes())
        assertTrue(runBlocking { racing.recognizeNext() })
        assertFalse(runBlocking { racing.recognizeNext() })
    }

    @Test
    fun recognizedProposalConfirmsIntoTheAppliedCopy() {
        val job = service.submit(tickRequest)
        assertTrue(runBlocking { service.recognizeNext() })
        val proposal = service.status(job.jobId).proposal()
        assertEquals(ProposalConfirmation(proposal.proposalId, ProposalState.APPLIED, listOf("s1")), service.confirm(proposal.proposalId))
        assertEquals("- [x] Buy milk\n", Files.readString(applied.resolve("Todo.md")))
        assertEquals(todo, Files.readString(root.resolve("Todo.md")))
    }

    @Test
    fun queuedGroupIsRecognizedAfterRestart() {
        val job = service.submit(tickRequest)
        assertTrue(runBlocking { restarted().recognizeNext() })
        service.status(job.jobId).proposal()
    }

    @Test
    fun recognizedGroupCompilesAgainstTheSubmittedSource() {
        val job = service.submit(tickRequest)
        Files.writeString(root.resolve("Todo.md"), "changed\n")
        assertTrue(runBlocking { service.recognizeNext() })
        val proposal = service.status(job.jobId).proposal()
        assertEquals(tickRequest.baseSourceHash, proposal.baseSourceHash)
        assertEquals(listOf(todo), proposal.hunks.single().before)
    }

    @Test
    fun failingRecognitionLeavesItsGroupsUnresolvedAndLaterJobsRecognized() {
        val failing = answering { if ("ink" in it) error("recognition failed") else toggle }
        val broken = failing.submit(request)
        val ticked = failing.submit(tickRequest)
        assertTrue(runBlocking { failing.recognizeNext() })
        assertTrue(runBlocking { failing.recognizeNext() })
        assertEquals(listOf(Unresolved(listOf("stroke"))), failing.status(broken.jobId).outcomes())
        assertEquals(null, stored(broken.jobId, "route"))
        failing.status(ticked.jobId).proposal()
    }

    @Test
    fun recognitionTimeoutLeavesItsGroupsUnresolvedAndTheWorkerRunning() =
        runBlocking {
            val timingOut =
                answering {
                    if ("ink" in it) withTimeout(1.milliseconds) { delay(1.seconds) }
                    toggle
                }
            val worker = launch(Dispatchers.IO) { timingOut.run() }
            val completions = async(start = CoroutineStart.UNDISPATCHED) { timingOut.completions.take(2).toList() }
            val slow = timingOut.submit(request)
            val ticked = timingOut.submit(tickRequest)
            assertEquals(listOf(slow.jobId, ticked.jobId), withTimeout(5.seconds) { completions.await() }.map { it.jobId })
            assertEquals(listOf(Unresolved(listOf("stroke"))), timingOut.status(slow.jobId).outcomes())
            timingOut.status(ticked.jobId).proposal()
            worker.cancelAndJoin()
        }

    @Test
    fun recogniserExceptionsLeaveTheirGroupsUnresolvedAndTheWorkerRunning() =
        runBlocking {
            val refusing =
                answering {
                    when {
                        "ink" in it -> throw AiException(502, "Model refused")
                        "late" in it -> "not json"
                        else -> toggle
                    }
                }
            val worker = launch(Dispatchers.IO) { refusing.run() }
            val completions = async(start = CoroutineStart.UNDISPATCHED) { refusing.completions.take(3).toList() }
            val refused = refusing.submit(request)
            val malformed = refusing.submit(request.copy(requestId = "late", actions = listOf(group.copy(groupId = "late"))))
            val ticked = refusing.submit(tickRequest)
            assertEquals(listOf("ink", "late", "tick"), withTimeout(5.seconds) { completions.await() }.map { it.groupId })
            assertEquals(listOf(Unresolved(listOf("stroke"))), refusing.status(refused.jobId).outcomes())
            assertEquals(listOf(Unresolved(listOf("stroke"))), refusing.status(malformed.jobId).outcomes())
            refusing.status(ticked.jobId).proposal()
            worker.cancelAndJoin()
        }

    @Test
    fun inkGroupsOfOneRequestReachTheModelInOneCall() =
        runBlocking {
            val calls = mutableListOf<List<String>>()
            val counting =
                answering {
                    calls += it
                    toggle
                }
            val completions = async(start = CoroutineStart.UNDISPATCHED) { counting.completions.take(2).toList() }
            val job = counting.submit(tickRequest.copy(actions = listOf(tick, group)))
            assertTrue(counting.recognizeNext())
            assertFalse(counting.recognizeNext())
            assertEquals(listOf(listOf("tick", "ink")), calls)
            val (ticked, untouched) = counting.status(job.jobId).outcomes()
            assertIs<Proposal>(assertIs<Explained>(ticked).edits.single())
            assertEquals(Unresolved(listOf("stroke")), untouched)
            assertEquals(listOf("tick", "ink"), withTimeout(5.seconds) { completions.await() }.map { it.groupId })
        }

    @Test
    fun crossGroupEditIsAProposalOnItsCarrierAndMergedOnTheOther() {
        val friday = fridayDelete.actions.single().candidates
        val mark = group.copy(groupId = "mark", candidates = friday)
        val words = group.copy(groupId = "words", strokes = listOf(Stroke("late", listOf(PenSample(0.0, 0.0, 9, 0.5)))))
        val joining = answering { reading("replace_range", "mark", "friday", "Monday", "stroke" to "MARK", "late" to "CONTENT") }
        val job = joining.submit(fridayDelete.copy(requestId = "joint", actions = listOf(words, mark)))
        assertTrue(runBlocking { joining.recognizeNext() })
        val (merged, carried) = joining.status(job.jobId).outcomes()
        assertEquals(Merged("mark"), merged)
        val proposal = assertIs<Proposal>(assertIs<Explained>(carried).edits.single())
        assertEquals("Ship **Monday**, review Friday.\n", applySplices(week, proposal.splices))
        assertEquals(listOf("stroke", "late"), proposal.strokeIds)
    }

    @Test
    fun invalidModelAnswerIsUnresolvedWithNoProposal() {
        val inventing = answering { reading("toggle_task", "tick", "missing", "", "s1" to "MARK") }
        val job = inventing.submit(tickRequest)
        assertTrue(runBlocking { inventing.recognizeNext() })
        assertEquals(listOf(Unresolved(listOf("s1"))), inventing.status(job.jobId).outcomes())
    }

    @Test
    fun runningWorkerRecognizesSubmissionsAndPublishesCompletions() =
        runBlocking {
            val worker = launch(Dispatchers.IO) { service.run() }
            val completion = async(start = CoroutineStart.UNDISPATCHED) { service.completions.first() }
            val job = service.submit(tickRequest)
            assertEquals(GroupCompletion(job.jobId, "tick", 1), withTimeout(5.seconds) { completion.await() })
            service.status(job.jobId).proposal()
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

    private fun restarted() = answering()

    /** A service whose model answers [reply] to the group IDs of each call. */
    private fun answering(reply: suspend (List<String>) -> String = { if ("tick" in it) toggle else none }) =
        AiProperties.Route(AiProperties.Provider.ANTHROPIC, "model").let { route ->
            val backend =
                object : AiBackend {
                    override suspend fun complete(
                        model: String,
                        prompt: Prompt,
                        schema: OutputSchema?,
                    ) = reply(
                        prompt.user
                            .mapNotNull { (it as? Part.Text)?.text }
                            .filter { it.startsWith("Group ") }
                            .map { it.lines().first().removePrefix("Group ") },
                    )
                }
            val properties =
                AiProperties(
                    AiProperties.OpenRouter("", ""),
                    AiProperties.Anthropic("", "key"),
                    AiProperties.SelfHosted("", ""),
                    AiProperties.Roles(route, route, route),
                )
            ConversionService(
                files,
                ConversionRepository(openDatabase(directory)),
                ConversionProperties(applied.toString()),
                RecognitionService(AiService(properties, mapOf(AiProperties.Provider.ANTHROPIC to backend))),
            )
        }

    /** A model answer of one edit with one reading. */
    private fun reading(
        operation: String,
        groupId: String,
        targetId: String,
        text: String,
        vararg strokes: Pair<String, String>,
    ): String {
        val used = strokes.joinToString(",") { (id, role) -> """{"strokeId":"$id","role":"$role"}""" }
        val fields = """"operation":"$operation","groupId":"$groupId","targetId":"$targetId","text":"$text","strokes":[$used]"""
        return """{"edits":[{"readings":[{$fields}]}]}"""
    }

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

    private fun ConversionJob.proposal() = assertIs<Proposal>(assertIs<Explained>(outcomes().single()).edits.single())
}
