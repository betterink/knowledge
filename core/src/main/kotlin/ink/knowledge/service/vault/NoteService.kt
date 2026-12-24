package ink.knowledge.service.vault

import ink.knowledge.models.vault.NoteChanges
import ink.knowledge.models.vault.ServedNote
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.openConflictIds
import ink.knowledge.repository.conversion.preparedPublications
import ink.knowledge.repository.vault.NoteSources
import ink.knowledge.repository.vault.SourceRevisions
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.vault.decodeNoteOrNull

class NoteService(
    private val files: FileService,
    private val repository: ConversionRepository,
) {
    /** Reads the note at [path] and records the version it returns. */
    fun serve(path: String): ServedNote =
        repository.transaction {
            // The query takes the write lock, so no exchange can start
            val unsettled = preparedPublications().find { it.notePath == path }
            val bytes = files.read(path)
            val hash = sha256(bytes)
            bytes.decodeNoteOrNull()?.let {
                NoteSources.retain(path, hash, it)
                if (unsettled == null || unsettled.expected == it) SourceRevisions.observe(path, it)
            }
            ServedNote(bytes, hash)
        }

    /** How each of [origins] reaches the note as it is now. */
    fun changes(
        path: String,
        origins: Set<String>,
    ): NoteChanges =
        repository.transaction {
            val hash = serve(path).hash
            val transformations = SourceRevisions.transformations(path, origins, hash)
            NoteChanges(
                hash,
                transformations,
                unavailableHashes = (origins - hash - transformations.map { it.fromSourceHash }.toSet()).toList(),
                openConflictIds = openConflictIds(path),
            )
        }
}
