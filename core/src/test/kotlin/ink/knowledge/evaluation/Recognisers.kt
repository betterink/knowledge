package ink.knowledge.evaluation

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.RecognizedEdit
import ink.knowledge.models.conversion.recognition.StrokeRole
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.models.conversion.recognition.UnsupportedRequest
import ink.knowledge.util.conversion.proposal.compile
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive
import kotlinx.serialization.json.decodeFromJsonElement
import kotlinx.serialization.json.encodeToJsonElement
import kotlinx.serialization.json.jsonObject

/** The first acceptable recognition, one reading per edit. */
internal fun List<RecognitionCase>.labelled() = scripted { case -> case.edits().map { listOf(it) } }

/** Every edit as a choice with its moved reading. */
internal fun List<RecognitionCase>.asking() = scripted { case -> case.edits().map { listOfNotNull(it, it.moved(case)) } }

/** Every edit moved to another candidate of its kind. */
internal fun List<RecognitionCase>.wrongTarget() = scripted { case -> case.edits().map { listOf(it.moved(case) ?: it) } }

/** Every edit on a candidate ID nobody offered. */
internal fun List<RecognitionCase>.unknownId() =
    scripted { case ->
        case.edits().map { listOf(it.copy(operation = it.operation.on("missing"))) }
    }

internal val silent: Recogniser = { _, _ -> Recognition(emptyList()) }

internal val failing: Recogniser = { _, _ -> error("scripted failure") }

/** Answers each case, found by its ink, from [readings]. */
private fun List<RecognitionCase>.scripted(readings: (RecognitionCase) -> List<List<ExpectedEdit>>): Recogniser =
    associateBy { it.groups() }.let { cases ->
        { groups, _ ->
            Recognition(
                readings(cases.getValue(groups)).map { edit ->
                    RecognizedEdit(
                        edit.map { Reading(it.groupId, it.operation, it.strokeIds.map { id -> StrokeUse(id, StrokeRole.CONTENT) }) },
                    )
                },
                cases
                    .getValue(groups)
                    .takeIf { it.unsupported }
                    ?.let { listOf(it.request()) }
                    .orEmpty(),
            )
        }
    }

private fun RecognitionCase.request() =
    UnsupportedRequest("scripted", emptyList(), groups().flatMap { group -> group.strokes.map { it.id } })

private fun RecognitionCase.edits() =
    answer.acceptable
        .first()
        .edits

/** This edit on the next free same-kind candidate that compiles. */
private fun ExpectedEdit.moved(case: RecognitionCase): ExpectedEdit? {
    val candidates = case.groups().first { it.groupId == groupId }.candidates
    val at = candidates.indexOfFirst { it.id == operation.targetId }
    val taken = case.edits().map { it.operation.targetId }
    return (candidates.drop(at + 1) + candidates.take(at))
        .filter { it.kind == candidates[at].kind && it.id !in taken }
        .sortedByDescending { it.markdown == candidates[at].markdown }
        .map { copy(operation = operation.on(it.id)) }
        .firstOrNull { it.operation.compile(candidates, strokeIds.toList(), "", case.source, case.request) is Proposal }
}

private fun Operation.on(targetId: String): Operation =
    ApiJson.decodeFromJsonElement(
        JsonObject(
            ApiJson.encodeToJsonElement<Operation>(this).jsonObject + ("targetId" to JsonPrimitive(targetId)),
        ),
    )
