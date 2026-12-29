package ink.knowledge.util.conversion.recognition

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.ink.Stroke

/** Short IDs for [groups] and their strokes in one prompt. */
internal class PromptIds(
    private val groups: List<InkGroup>,
) {
    private val groupIds = groups.map(InkGroup::groupId).numbered("g")
    private val strokeIds = groups.flatMap { it.strokes.map(Stroke::id) }.numbered("s")
    private val groupsByShort = groupIds.inverted()
    private val strokesByShort = strokeIds.inverted()

    fun shortened() =
        groups.map { group ->
            group.copy(
                groupId = groupIds.getValue(group.groupId),
                strokes = group.strokes.map { it.copy(id = strokeIds.getValue(it.id)) },
            )
        }

    /** An ID not in the prompt must match no real one. */
    fun group(id: String) = groupsByShort[id] ?: unknown(id)

    fun stroke(id: String) = strokesByShort[id] ?: unknown(id)
}

private fun unknown(id: String) = "unknown $id"

private fun List<String>.numbered(prefix: String) = distinct().withIndex().associate { (index, id) -> id to "$prefix${index + 1}" }

private fun Map<String, String>.inverted() = entries.associate { (id, short) -> short to id }
