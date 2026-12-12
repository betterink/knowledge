package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.PreviewHunk
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.factory.VaultFactory
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.runBlocking
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertIs

class ConversionServiceTest {
    private val week = "Ship **Friday**, review Friday.\n"
    private val root = VaultFactory.create().also { Files.writeString(it.resolve("Week.md"), week) }
    private val files = FileService(VaultFactory.properties(root))
    private val directory = Files.createTempDirectory("conversions")
    private val service = ConversionService(files, ConversionRepository(openDatabase(directory)))
    private val group =
        InkGroup(
            groupId = "ink",
            revision = 1,
            candidates = emptyList(),
            strokes = listOf(Stroke("stroke", listOf(PenSample(0.0, 0.0, 0, 0.5)))),
            capture = CaptureFrame(ContentRect(0.0, 0.0, 1.0, 1.0), 1.0, PngImage("ink"), PngImage("page")),
        )
    private val request = ConversionRequest("request", "Home.md", files.version("Home.md").hash, listOf(group))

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
    fun unknownJobReturnsNotFound() {
        assertFailsWith<NotFoundException> { service.status("missing") }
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

    private fun restarted() = ConversionService(files, ConversionRepository(openDatabase(directory)))

    private fun ConversionJob.outcomes() = groups.map { it.outcome }
}
