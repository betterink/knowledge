package ink.knowledge.repository.conversion

import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.jdbc.insertIgnore
import org.jetbrains.exposed.v1.jdbc.select

internal object NoteSources : Table("note_sources") {
    val notePath = text("note_path")
    val sourceHash = text("source_hash")
    val noteSource = text("source")

    override val primaryKey = PrimaryKey(notePath, sourceHash)
}

internal fun ConversionRepository.Tx.retainSource(
    path: String,
    hash: String,
    markdown: String,
) {
    NoteSources.insertIgnore {
        it[notePath] = path
        it[sourceHash] = hash.lowercase()
        it[noteSource] = markdown
    }
}

internal fun ConversionRepository.Tx.retainedSource(
    path: String,
    hash: String,
): String? =
    NoteSources
        .select(NoteSources.noteSource)
        .where { (NoteSources.notePath eq path) and (NoteSources.sourceHash eq hash.lowercase()) }
        .singleOrNull()
        ?.get(NoteSources.noteSource)
