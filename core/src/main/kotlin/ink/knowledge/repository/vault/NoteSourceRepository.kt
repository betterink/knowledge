package ink.knowledge.repository.vault

import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.insertIgnore
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.transactions.transaction

/** Every note version a client was served or submitted, by path and hash. */
class NoteSourceRepository(
    private val database: Database,
) {
    fun retain(
        path: String,
        hash: String,
        markdown: String,
    ) = transaction(database) { NoteSources.retain(path, hash, markdown) }

    fun find(
        path: String,
        hash: String,
    ): String? = transaction(database) { NoteSources.find(path, hash) }
}

/** Its functions join the caller's transaction. */
internal object NoteSources : Table("note_sources") {
    val notePath = text("note_path")
    val sourceHash = text("source_hash")
    val noteSource = text("source")

    override val primaryKey = PrimaryKey(notePath, sourceHash)

    fun retain(
        path: String,
        hash: String,
        markdown: String,
    ) {
        insertIgnore {
            it[notePath] = path
            it[sourceHash] = hash.lowercase()
            it[noteSource] = markdown
        }
    }

    fun find(
        path: String,
        hash: String,
    ): String? =
        select(noteSource)
            .where { (notePath eq path) and (sourceHash eq hash.lowercase()) }
            .singleOrNull()
            ?.get(noteSource)
}
