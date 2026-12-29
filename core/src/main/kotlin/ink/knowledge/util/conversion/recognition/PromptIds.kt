package ink.knowledge.util.conversion.recognition

import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.ink.Stroke

/** Short IDs for [groups] and their strokes, as the model repeats one for every stroke. */
internal class PromptIds(
    private val groups: List<InkGroup>,
) {
    private val groupIds = groups.map(InkGroup::groupId).numbered("g")
    private val strokeIds = groups.flatMap { it.strokes.map(Stroke::id) }.numbered("s")

    fun shortened() =
        groups.map { group ->
            group.copy(
                groupId = groupIds.getValue(group.groupId),
                strokes = group.strokes.map { it.copy(id = strokeIds.getValue(it.id)) },
            )
        }

    private val groupsByShort = groupIds.inverted()
    private val strokesByShort = strokeIds.inverted()

    /** An ID the prompt did not give stays as it is, for the verifier to drop. */
    fun group(id: String) = groupsByShort[id] ?: id

    fun stroke(id: String) = strokesByShort[id] ?: id
}

private fun List<String>.numbered(prefix: String) = distinct().withIndex().associate { (index, id) -> id to "$prefix${index + 1}" }

private fun Map<String, String>.inverted() = entries.associate { (id, short) -> short to id }
