package ink.knowledge.evaluation

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.TextRange
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.conversion.recognition.Dropped
import ink.knowledge.models.conversion.recognition.Reading
import ink.knowledge.models.conversion.recognition.Recognition
import ink.knowledge.models.conversion.recognition.StrokeUse
import ink.knowledge.models.conversion.recognition.Verified
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.proposal.compile
import ink.knowledge.util.conversion.recognition.outcomes
import kotlinx.serialization.json.encodeToJsonElement
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive

/** Reads every ink group of one request jointly. */
internal typealias Recogniser = suspend (groups: List<InkGroup>, source: String) -> Recognition

internal enum class RecognitionVerdict {
    CORRECT,
    ASKED,
    NEEDLESS_ASK,
    WRONG,
    INCOMPLETE,
    ERROR,
}

/** How the first wrong edit differs from the answer. */
internal enum class RecognitionWrong {
    TARGET,
    TEXT,
    OPERATION,
    EXTRA_EDIT,
}

internal enum class RecognitionStage {
    MODEL,
    VERIFICATION,
    ERROR,
}

/** An edit by operation type and resolved target. */
internal data class RecognitionEdit(
    val operation: String,
    val target: Pair<TargetKind, TextRange>?,
    val text: String?,
    val strokeIds: Set<String>,
)

/** Each [actual] entry holds one edit's surviving readings. */
internal data class RecognitionScore(
    val verdict: RecognitionVerdict,
    val wrong: RecognitionWrong?,
    val stage: RecognitionStage?,
    val actual: List<List<RecognitionEdit>>,
)

internal data class RecognitionResult(
    val case: RecognitionCase,
    val score: RecognitionScore,
    val latencyMs: Long,
    val explanation: Recognition?,
    val outcomes: Map<String, GroupOutcome>,
    val dropped: List<Dropped>,
    val error: String?,
)

/** A reading as its edit and compiled splices. */
private data class Read(
    val edit: RecognitionEdit,
    val splices: List<Splice>,
)

/** Readings per edit as received, and the strokes left over. */
private data class Received(
    val edits: List<List<Read>>,
    val unresolved: Set<String>,
)

internal fun RecognitionCase.groups() = request.actions.filterIsInstance<InkGroup>()

/** Times [recognise] on every case and scores what survives verification. */
internal suspend fun recognitionRun(
    cases: List<RecognitionCase>,
    clock: () -> Long = System::currentTimeMillis,
    recognise: Recogniser,
): List<RecognitionResult> =
    cases.map { case ->
        val start = clock()
        val explained = runCatching { recognise(case.groups(), case.source) }
        val latency = clock() - start
        explained.fold(
            { explanation ->
                val verified = explanation.outcomes(case.groups(), case.source, case.request)
                RecognitionResult(case, case.score(explanation, verified), latency, explanation, verified.outcomes, verified.dropped, null)
            },
            {
                RecognitionResult(
                    case,
                    RecognitionScore(RecognitionVerdict.ERROR, null, RecognitionStage.ERROR, emptyList()),
                    latency,
                    null,
                    emptyMap(),
                    emptyList(),
                    "$it",
                )
            },
        )
    }

/** Scores what the writer receives against the answer record. */
internal fun RecognitionCase.score(
    explanation: Recognition,
    verified: Verified,
): RecognitionScore {
    val dropped = verified.dropped.map { it.edit to it.reading }
    val surviving =
        explanation.edits.mapIndexed { edit, explained ->
            explained.readings.filterIndexed { at, _ -> edit to at !in dropped && edit to null !in dropped }
        }
    val unresolved =
        verified.outcomes.values.flatMap {
            when (it) {
                is Unresolved -> it.strokeIds
                is Recognised -> it.unresolvedStrokeIds
                else -> emptyList()
            }
        }
    val received = received(surviving, unresolved.toSet())
    val read =
        explanation.edits
            .flatMap { it.readings }
            .flatMap { it.strokes }
            .map(StrokeUse::strokeId)
    val raw = received(explanation.edits.map { it.readings }, groups().flatMap { it.strokes }.map(Stroke::id).toSet() - read.toSet())
    val good = setOf(RecognitionVerdict.CORRECT, RecognitionVerdict.ASKED)
    val (verdict, wrong) = verdict(received)
    val stage =
        when {
            verdict in good -> null
            verdict(raw).first in good -> RecognitionStage.VERIFICATION
            else -> RecognitionStage.MODEL
        }
    return RecognitionScore(verdict, wrong, stage, received.edits.map { it.map(Read::edit) })
}

/** The edits of each acceptable recognition, in answer order. */
internal fun RecognitionCase.expected(): List<List<RecognitionEdit>> =
    answer.acceptable.map { explanation -> explanation.edits.map { it.operation.edit(it.groupId, it.strokeIds, groups()) } }

private fun RecognitionCase.received(
    edits: List<List<Reading>>,
    unresolved: Set<String>,
) = Received(
    edits.filter { it.isNotEmpty() }.map { readings ->
        readings.map { reading ->
            val ids = reading.strokes.map(StrokeUse::strokeId).distinct()
            val candidates =
                groups()
                    .find { it.groupId == reading.groupId }
                    ?.candidates
                    .orEmpty()
            Read(
                reading.operation.edit(reading.groupId, ids.toSet(), groups()),
                (reading.operation.compile(candidates, ids, "", source, request) as? Proposal)?.splices.orEmpty(),
            )
        }
    },
    unresolved,
)

private fun Operation.edit(
    groupId: String,
    strokeIds: Set<String>,
    groups: List<InkGroup>,
): RecognitionEdit {
    val fields = ApiJson.encodeToJsonElement<Operation>(this).jsonObject
    val target = groups.find { it.groupId == groupId }?.candidates?.find { it.id == targetId }
    return RecognitionEdit(
        fields.getValue("kind").jsonPrimitive.content,
        target?.let { it.kind to TextRange(it.start, it.end) },
        fields["text"]?.jsonPrimitive?.content,
        strokeIds,
    )
}

/** ERROR aside, WRONG outranks a full answer, which outranks INCOMPLETE. */
private fun RecognitionCase.verdict(received: Received): Pair<RecognitionVerdict, RecognitionWrong?> {
    val acceptable = answer.acceptable.zip(expected())
    val known = acceptable.flatMap { it.second }
    val wrong =
        received.edits
            .firstOrNull { readings -> readings.none { it.edit in known } }
            ?.first()
            ?.edit
    val full =
        acceptable.any { (explanation, edits) ->
            received.taken(edits)?.let { taken ->
                taken.size == edits.size &&
                    received.unresolved + received.passedOver(taken) == explanation.unresolvedStrokeIds &&
                    applySplices(source, taken.flatMap(Read::splices).sortedWith(compareBy(Splice::start, Splice::end))) ==
                    explanation.markdown
            } == true
        }
    val partial =
        acceptable.any { (_, edits) ->
            received.taken(edits)?.let { taken ->
                (edits - taken.map(Read::edit).toSet()).all { received.unresolved.containsAll(it.strokeIds) }
            } == true
        }
    return when {
        wrong != null -> RecognitionVerdict.WRONG to wrong.differsFrom(known)
        full && received.edits.all { it.size == 1 } -> RecognitionVerdict.CORRECT to null
        full && answer.mayAsk -> RecognitionVerdict.ASKED to null
        full -> RecognitionVerdict.NEEDLESS_ASK to null
        partial -> RecognitionVerdict.INCOMPLETE to null
        else -> RecognitionVerdict.WRONG to null
    }
}

/** Strokes only readings outside [taken] use. */
private fun Received.passedOver(taken: List<Read>) =
    edits.flatten().flatMap { it.edit.strokeIds } - taken.flatMap { it.edit.strokeIds }.toSet()

/** One distinct reading per received edit among [edits], or null. */
private fun Received.taken(edits: List<RecognitionEdit>): List<Read>? =
    this.edits
        .fold(listOf(emptyList<Read>())) { selections, readings ->
            selections.flatMap { chosen ->
                readings.filter { it.edit in edits && chosen.none { taken -> taken.edit == it.edit } }.map { chosen + it }
            }
        }.firstOrNull()

private fun RecognitionEdit.differsFrom(known: List<RecognitionEdit>) =
    when {
        known.any { it.operation == operation && it.text == text && it.target != target } -> RecognitionWrong.TARGET
        known.any { it.operation == operation && it.target == target && it.text != text } -> RecognitionWrong.TEXT
        known.any { it.operation != operation && it.strokeIds.any(strokeIds::contains) } -> RecognitionWrong.OPERATION
        else -> RecognitionWrong.EXTRA_EDIT
    }
