package ink.knowledge.util.conflict

import java.util.UUID

/** Stable across retries of the same edits. */
internal fun conflictId(vararg parts: String): String =
    UUID.nameUUIDFromBytes(parts.sorted().joinToString("\n").encodeToByteArray()).toString()
