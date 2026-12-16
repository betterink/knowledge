package ink.knowledge.service.conversion

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ConversionGroupStatus
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.GroupCompletion
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.ProposalConfirmation
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.Superseded
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.conversion.proposals
import ink.knowledge.models.ink.Stroke
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.RecordedState
import ink.knowledge.repository.conversion.StoredConfirmation
import ink.knowledge.repository.conversion.StoredJob
import ink.knowledge.repository.conversion.StoredProposal
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.proposal.compile
import ink.knowledge.util.conversion.recognition.outcomes
import ink.knowledge.util.conversion.validateConversion
import ink.knowledge.util.hash.sha256
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.consumeEach
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.asSharedFlow
import org.slf4j.LoggerFactory
import java.nio.channels.FileChannel
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.StandardCopyOption
import java.nio.file.StandardOpenOption
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

private val log = LoggerFactory.getLogger(ConversionService::class.java)

class ConversionService(
    private val files: FileService,
    private val repository: ConversionRepository,
    properties: ConversionProperties,
    private val recognition: RecognitionService,
) {
    private val lock = Any()
    private val wake = Channel<Unit>(Channel.CONFLATED)
    private val completed = MutableSharedFlow<GroupCompletion>(extraBufferCapacity = 64)

    /** Hints that a group result was recorded; a missed hint is still readable through [status]. */
    val completions: SharedFlow<GroupCompletion> = completed.asSharedFlow()
    private val noteLocks = ConcurrentHashMap<String, Any>()
    private val notes = AppliedNotes(files, Path.of(properties.writeRoot).toAbsolutePath().normalize())

    fun submit(request: ConversionRequest): ConversionJob {
        // Find job if exists and return snapshot
        synchronized(lock) { repository.transaction { existingJob(request) } }?.let { return it }
        val note = validateConversion(request, files::read).getValue(request.notePath)
        val outcomes = request.actions.map { (it as? ExplicitCommand)?.compile(note, request) ?: Queued }

        return synchronized(lock) {
            repository.transaction { existingJob(request) ?: queue(request, outcomes, note) }
        }.also { wake.trySend(Unit) }
    }

    /** Recognises queued ink groups at start and after each submission, until cancelled. */
    suspend fun run(): Unit =
        wake.apply { trySend(Unit) }.consumeEach {
            try {
                drain()
            } catch (e: Exception) {
                currentCoroutineContext().ensureActive()
                log.warn("Conversion worker failed; retrying on the next submission", e)
            }
        }

    /** Recognises the oldest job's queued latest groups in one call; false when none is queued. */
    internal suspend fun recognizeNext(): Boolean {
        val next = synchronized(lock) { repository.transaction { nextQueued() } } ?: return false
        val groups = next.positions.map { it to next.request.actions[it] as InkGroup }
        val outcomes = next.source?.let { recognize(groups.map { (_, group) -> group }, it, next.request) }
        synchronized(lock) {
            repository.transaction {
                groups.filter { (position, group) ->
                    val outcome = outcomes?.getValue(group.groupId) ?: Unresolved(group.strokes.map(Stroke::id))
                    record(next.jobId, position, outcome, "joint".takeIf { outcomes != null })
                }
            }
        }.forEach { (_, group) -> completed.tryEmit(GroupCompletion(next.jobId, group.groupId, group.revision)) }
        return true
    }

    fun status(jobId: String): ConversionJob =
        synchronized(lock) { repository.transaction { jobById(jobId) } }?.snapshot()
            ?: throw NotFoundException("Conversion job not found: $jobId")

    private tailrec suspend fun drain() {
        if (recognizeNext()) drain()
    }

    /** Verified outcomes by group ID, or null when recognition fails. */
    private suspend fun recognize(
        groups: List<InkGroup>,
        source: String,
        request: ConversionRequest,
    ): Map<String, GroupOutcome>? =
        try {
            recognition
                .recognize(groups, source)
                .outcomes(groups, source, request)
                .also { if (it.dropped.isNotEmpty()) log.info("Request ${request.requestId} dropped ${it.dropped}") }
                .outcomes
        } catch (e: Exception) {
            currentCoroutineContext().ensureActive()
            log.warn("Recognition failed for request ${request.requestId}; recording its groups unresolved", e)
            null
        }

    /** Applies at most once; takes the note lock before [lock]. */
    fun confirm(proposalId: String): ProposalConfirmation =
        synchronized(noteLocks.computeIfAbsent(stored(proposalId).notePath) { Any() }) {
            val stored = stored(proposalId)
            val proposal =
                stored.group.outcome.proposals
                    .single { it.proposalId == proposalId }
            val state = stored.confirmation?.stateOf(proposalId) ?: stored.settle(proposal)
            ProposalConfirmation(proposalId, state, proposal.strokeIds.takeIf { state == ProposalState.APPLIED }.orEmpty())
        }

    private fun stored(proposalId: String): StoredProposal =
        synchronized(lock) { repository.transaction { proposal(proposalId) } }
            ?: throw NotFoundException("Proposal not found: $proposalId")

    /** Settles from the live note; supersession stays unrecorded. */
    private fun StoredProposal.settle(proposal: Proposal): ProposalState {
        val live = notes.read(notePath)
        val hash = sha256(live)
        val landed = group.outcome.proposals.firstOrNull { it.resultHash.equals(hash, ignoreCase = true) }
        val confirmation =
            when {
                landed != null -> StoredConfirmation(landed.proposalId, RecordedState.APPLIED)
                group.revision < group.latestRevision -> return ProposalState.SUPERSEDED
                proposal.baseSourceHash.equals(hash, ignoreCase = true) -> {
                    notes.write(notePath, applySplices(live.decodeToString(), proposal.splices).encodeToByteArray())
                    StoredConfirmation(proposal.proposalId, RecordedState.APPLIED)
                }
                else -> StoredConfirmation(proposal.proposalId, RecordedState.STALE)
            }
        synchronized(lock) {
            repository.transaction { recordConfirmation(jobId, group.groupId, confirmation.proposalId, confirmation.state) }
        }
        return confirmation.stateOf(proposal.proposalId)
    }

    /** One recorded row answers for its whole group. */
    private fun StoredConfirmation.stateOf(proposalId: String): ProposalState =
        when (state) {
            RecordedState.STALE -> ProposalState.STALE
            RecordedState.APPLIED -> if (this.proposalId == proposalId) ProposalState.APPLIED else ProposalState.SPENT
        }

    private fun ConversionRepository.Tx.existingJob(request: ConversionRequest): ConversionJob? =
        jobByRequestId(request.requestId)?.let {
            if (it.request != request) {
                throw ConflictException("Request ID already used: ${request.requestId}")
            }
            it.snapshot()
        }

    private fun ConversionRepository.Tx.queue(
        request: ConversionRequest,
        outcomes: List<GroupOutcome>,
        source: String,
    ): ConversionJob {
        request.actions.firstOrNull { it.revision == latestRevision(request.notePath, it.groupId) }?.let {
            throw ConflictException("Group revision is already queued: ${it.groupId}")
        }

        return insert(UUID.randomUUID().toString(), request, outcomes, source).snapshot()
    }

    private fun StoredJob.snapshot(): ConversionJob =
        ConversionJob(
            jobId,
            request.requestId,
            groups.map { ConversionGroupStatus(it.groupId, it.revision, if (it.revision < it.latestRevision) Superseded else it.outcome) },
        )
}

/** Note copies under [root], resolved by the vault path policy. */
private class AppliedNotes(
    private val files: FileService,
    private val root: Path,
) {
    fun read(path: String): ByteArray = target(path).takeIf { Files.isRegularFile(it) }?.let(Files::readAllBytes) ?: files.read(path)

    fun write(
        path: String,
        bytes: ByteArray,
    ) {
        val target = target(path)
        Files.createDirectories(target.parent)
        val temporary = Files.createTempFile(target.parent, ".${target.fileName}", ".tmp")
        try {
            Files.write(temporary, bytes)
            FileChannel.open(temporary, StandardOpenOption.WRITE).use { it.force(true) }
            Files.move(temporary, target, StandardCopyOption.ATOMIC_MOVE)
        } finally {
            Files.deleteIfExists(temporary)
        }
    }

    private fun target(path: String): Path = root.resolve(files.root.relativize(files.existingFile(path)))
}
