package ink.knowledge.service.vault

import ink.knowledge.models.vault.ServedNote
import ink.knowledge.repository.vault.NoteSourceRepository
import ink.knowledge.util.hash.sha256
import ink.knowledge.util.vault.decodeNoteOrNull

class NoteService(
    private val files: FileService,
    private val sources: NoteSourceRepository,
) {
    /** Reads the note at [path] and retains the version it returns. */
    fun serve(path: String): ServedNote {
        val bytes = files.read(path)
        val hash = sha256(bytes)
        bytes.decodeNoteOrNull()?.let { sources.retain(path, hash, it) }
        return ServedNote(bytes, hash)
    }
}
