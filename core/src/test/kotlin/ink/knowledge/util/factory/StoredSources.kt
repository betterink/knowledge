package ink.knowledge.util.factory

import ink.knowledge.repository.vault.NoteSources
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.transactions.transaction

internal fun Database.noteSource(
    path: String,
    hash: String,
): String? = transaction(this) { NoteSources.find(path, hash) }
