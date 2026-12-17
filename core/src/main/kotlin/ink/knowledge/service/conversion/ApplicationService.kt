package ink.knowledge.service.conversion

import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ProposalApplication
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.RecordedState
import ink.knowledge.repository.conversion.StoredApplication
import ink.knowledge.repository.conversion.StoredTarget
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.conversion.application.Leaf
import ink.knowledge.util.conversion.application.leaves
import ink.knowledge.util.conversion.application.leavesUnder
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.hash.sha256
import java.nio.channels.FileChannel
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.StandardCopyOption
import java.nio.file.StandardOpenOption
import java.util.concurrent.ConcurrentHashMap

/** Applies reviewed proposals into note copies, each edit at most once. */
class ApplicationService(
    files: FileService,
    private val repository: ConversionRepository,
    properties: ConversionProperties,
) {
    private val noteLocks = ConcurrentHashMap<String, Any>()
    private val notes = AppliedNotes(files, Path.of(properties.writeRoot).toAbsolutePath().normalize())

    /** Applies the pending proposals under [id]; ambiguous edits apply only by choice. */
    fun apply(id: String): ApplicationReceipt =
        synchronized(noteLocks.computeIfAbsent(target(id).notePath) { Any() }) {
            target(id).settle(id).receipt(id)
        }

    private fun target(id: String): StoredTarget =
        repository.transaction { target(id) } ?: throw NotFoundException("Application target not found: $id")

    /** Writes from the job source plus every applied proposal; supersession stays unrecorded. */
    private fun StoredTarget.settle(id: String): StoredTarget {
        val recorded = applications.map(StoredApplication::editId).toSet()
        val pending = group.outcome.leaves.filterNot { it.editId in recorded }
        val selected = group.outcome.leavesUnder(id).filter { it in pending && (!it.choice || it.proposal.proposalId == id) }
        if (selected.isEmpty()) return this
        val applied = groups.flatMap { it.outcome.leaves }.filter { leaf -> applications.any { it.applies(leaf) } }
        val hash = sha256(notes.read(notePath))

        fun result(added: List<Leaf>) = applySplices(source, (applied + added).flatMap { it.proposal.splices }.sortedBy { it.start })

        fun matches(added: List<Leaf>) = sha256(result(added).encodeToByteArray()) == hash
        val landed = (listOf(pending.filterNot(Leaf::choice)) + pending.map(::listOf)).firstOrNull { it.isNotEmpty() && matches(it) }
        val recording =
            when {
                landed != null -> landed.map { it.recorded(RecordedState.APPLIED) }
                group.revision < group.latestRevision -> return this
                matches(emptyList()) -> {
                    notes.write(notePath, result(selected).encodeToByteArray())
                    selected.map { it.recorded(RecordedState.APPLIED) }
                }
                else -> selected.map { it.recorded(RecordedState.STALE) }
            }
        repository.transaction { recordApplications(jobId, recording) }
        return copy(applications = applications + recording)
    }

    private fun StoredTarget.receipt(id: String): ApplicationReceipt =
        ApplicationReceipt(
            id,
            group.outcome.leavesUnder(id).map { leaf ->
                val state = stateOf(leaf)
                ProposalApplication(
                    leaf.proposal.proposalId,
                    state,
                    leaf.proposal.strokeIds
                        .takeIf { state == ProposalState.APPLIED }
                        .orEmpty(),
                )
            },
        )

    /** One recorded row answers for every choice of its edit. */
    private fun StoredTarget.stateOf(leaf: Leaf): ProposalState =
        applications.find { it.editId == leaf.editId }?.let {
            when {
                it.state == RecordedState.STALE -> ProposalState.STALE
                it.proposalId == leaf.proposal.proposalId -> ProposalState.APPLIED
                else -> ProposalState.SPENT
            }
        } ?: if (group.revision < group.latestRevision) ProposalState.SUPERSEDED else ProposalState.PENDING

    private fun StoredApplication.applies(leaf: Leaf) = state == RecordedState.APPLIED && proposalId == leaf.proposal.proposalId

    private fun Leaf.recorded(state: RecordedState) = StoredApplication(editId, proposal.proposalId, state)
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
