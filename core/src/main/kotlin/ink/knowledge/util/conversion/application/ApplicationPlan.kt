package ink.knowledge.util.conversion.application

import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.markdown.sourceSplices

/** Where selected edits land on the live note. */
internal data class ApplicationPlan(
    val source: String,
    val applied: List<Leaf>,
    /** Edits the live note already contains. */
    val satisfied: List<Leaf>,
    val held: List<HeldEdits>,
)

/** Edits that wait together for review. */
internal data class HeldEdits(
    val leaves: List<Leaf>,
    val conflicts: List<SourceConflict>,
    val base: String,
    val proposed: String,
)

/** One job's edits over its [captured] source; [published] ones landed. */
internal data class JobEdits(
    val jobId: String,
    val captured: String,
    val published: List<Leaf>,
    val selected: List<Leaf>,
)

/** This job's landed edits beside those [selected] picks. */
internal fun StoredTarget.edits(
    recorded: List<StoredReceipt>,
    selected: (Leaf) -> Boolean,
): JobEdits {
    val landed = recorded.filter { it.landed }.map { it.edit }.toSet()
    val leaves = groups.flatMap { it.outcome.leaves }
    return JobEdits(jobId, source, leaves.filter { it.selected in landed }, leaves.filter(selected))
}

/** Plans each job on the source the previous one leaves. */
internal fun planApplications(
    jobs: List<JobEdits>,
    current: ByteArray,
): List<ApplicationPlan> =
    jobs.fold(emptyList()) { plans, job ->
        plans + planApplication(job.captured, job.published, job.selected, plans.lastOrNull()?.source?.encodeToByteArray() ?: current)
    }

/** Merges [selected] into [current]; [published] edits explain how [captured] became the expected note. */
internal fun planApplication(
    captured: String,
    published: List<Leaf>,
    selected: List<Leaf>,
    current: ByteArray,
): ApplicationPlan =
    selected.coupled().fold(
        ApplicationPlan(current.decodeToString(throwOnInvalidSequence = true), emptyList(), emptyList(), emptyList()),
    ) { plan, leaves ->
        val expected = (published + plan.applied + plan.satisfied).filterNot { it.overlaps(leaves) }.apart()
        val base = captured.with(expected)
        val proposed = captured.with(expected + leaves)
        val merge = mergeSources(base.encodeToByteArray(), proposed.encodeToByteArray(), plan.source.encodeToByteArray())
        when (merge) {
            is ConflictedSource -> plan.copy(held = plan.held + HeldEdits(leaves, merge.conflicts, base, proposed))
            is MergedSource if merge.source == plan.source -> plan.copy(satisfied = plan.satisfied + leaves)
            is MergedSource -> plan.copy(source = merge.source, applied = plan.applied + leaves)
        }
    }

/** The selected edits as splices of [expected], else its diff. */
internal fun publishedSplices(
    jobs: List<JobEdits>,
    expected: String,
    candidate: String,
): List<Splice>? {
    val placed = jobs.flatMap { it.placedOn(expected) }
    return placed
        .filterNotNull()
        .sortedWith(compareBy(Splice::start, Splice::end))
        .takeIf { it.size == placed.size && it.areApart() && applySplices(expected, it) == candidate }
        ?: sourceSplices(expected, candidate)
}

/** Null for each edit whose place on [expected] is unproven. */
private fun JobEdits.placedOn(expected: String): List<Splice?> {
    val earlier = published.filterNot { it.overlaps(selected) }.apart()
    val external = sourceSplices(captured.with(earlier), expected)
    return selected.placed.map { edit -> external?.let { edit.splice.after(earlier.placed.before(edit))?.after(it) } }
}

private fun List<Splice>.areApart() = zipWithNext().all { (a, b) -> a.end <= b.start }

/** Whether [live] already holds every change from [expected] to [external]. */
internal fun alreadyHolds(
    expected: String,
    external: String,
    live: String,
): Boolean = mergeSources(expected.encodeToByteArray(), external.encodeToByteArray(), live.encodeToByteArray()) == MergedSource(live)

/** Groups edits that share strokes or touch, never overlapping ones. */
private fun List<Leaf>.coupled(): List<List<Leaf>> =
    fold(emptyList()) { groups, leaf ->
        val joined =
            groups.filter { group -> group.any(leaf::dependsOn) }.fold(emptyList<List<Leaf>>()) { joined, group ->
                if (group.any { it.overlaps(joined.flatten() + leaf) }) joined else joined + listOf(group)
            }
        ((groups - joined.toSet()) + listOf(joined.flatten() + leaf)).sortedBy { indexOf(it.first()) }
    }

/** Keeps the first of the edits that overlap. */
private fun List<Leaf>.apart(): List<Leaf> = fold(emptyList()) { kept, leaf -> if (leaf.overlaps(kept)) kept else kept + leaf }

private fun Leaf.dependsOn(other: Leaf): Boolean =
    proposal.strokeIds.any(other.proposal.strokeIds::contains) ||
        proposal.splices.any { a -> other.proposal.splices.any { b -> a.start <= b.end && b.start <= a.end } }

private fun Leaf.overlaps(others: List<Leaf>): Boolean =
    others.any { other -> proposal.splices.any { a -> other.proposal.splices.any { b -> a.start < b.end && b.start < a.end } } }

private fun String.with(leaves: List<Leaf>): String = applySplices(this, leaves.splices)

private val List<Leaf>.splices get() = placed.map(PlacedSplice::splice)

private val List<Leaf>.placed
    get() =
        flatMap { leaf -> leaf.proposal.splices.map { PlacedSplice(it, leaf.proposal.position) } }
            .sortedWith(compareBy({ it.splice.start }, { it.splice.end }, PlacedSplice::position))

/** A splice with the reading order of its edit. */
private data class PlacedSplice(
    val splice: Splice,
    val position: Int,
)

/** Leaves out insertions at the offset of [edit] that read after it. */
private fun List<PlacedSplice>.before(edit: PlacedSplice): List<Splice> =
    filterNot { it.splice.start == edit.splice.end && it.splice.end == edit.splice.start && it.position > edit.position }
        .map(PlacedSplice::splice)

/** This splice once [edits] are in place; null when they touch the same text. */
private fun Splice.after(edits: List<Splice>): Splice? {
    val (before, rest) = edits.partition { it.end <= start }
    val shift = before.sumOf { it.text.length - (it.end - it.start) }
    return copy(start = start + shift, end = end + shift).takeIf { rest.none { it.start < end } }
}
