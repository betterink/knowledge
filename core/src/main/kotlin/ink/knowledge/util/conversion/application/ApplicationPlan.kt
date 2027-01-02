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

/** One job's edits over its [captured] source; [published] ones landed since. */
internal data class JobEdits(
    val jobId: String,
    val captured: String,
    val published: List<Leaf>,
    val selected: List<Leaf>,
)

/** The edits [selected] picks, beside every job's landed ones. */
internal fun StoredTarget.edits(
    recorded: List<StoredReceipt>,
    published: List<Pair<String, StoredTarget>>,
    selected: (Leaf) -> Boolean,
): JobEdits {
    val landed = recorded.filter { it.landed }.map { it.edit }.toSet()
    val leaves = groups.flatMap { it.outcome.leaves }
    val inOrder =
        published.mapNotNull { (id, target) ->
            val leaf = target.group.outcome.leaf(id)
            leaf?.movedTo(source, target.source, target.jobId.takeIf { it != jobId })
        }
    return JobEdits(jobId, source, leaves.filter { it.selected in landed } - inOrder.toSet() + inOrder, leaves.filter(selected))
}

/** This edit of [source] over [captured]; null when unproven. */
private fun Leaf.movedTo(
    captured: String,
    source: String,
    otherJob: String?,
): Leaf? {
    val changes = sourceSplices(source, captured) ?: return null
    val splices = proposal.splices.mapNotNull { it.after(changes) }
    return copy(proposal = proposal.copy(splices = splices), otherJob = otherJob).takeIf { splices.size == proposal.splices.size }
}

/** Plans each job on the source the previous one leaves. */
internal fun planApplications(
    jobs: List<JobEdits>,
    current: ByteArray,
): List<ApplicationPlan> =
    jobs.fold(emptyList()) { plans, job ->
        val planned =
            jobs.zip(plans).flatMap { (other, plan) ->
                plan.applied.mapNotNull { it.movedTo(job.captured, other.captured, other.jobId) }
            }
        val source = plans.lastOrNull()?.source?.encodeToByteArray() ?: current
        plans + planApplication(job.captured, job.published + planned, job.selected, source)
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
        val landed = published + plan.applied + plan.satisfied
        val expected = landed.filterNot { it.overlaps(leaves) }.apart()
        val kept = expected + leaves
        val base = captured.with(expected)
        val proposed = applySplices(captured, (landed + leaves).placed.filter { it.leaf in kept }.map(PlacedSplice::splice))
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
    return selected.placed.map { edit -> external?.let { edit.splice.after(earlier.before(edit))?.after(it) } }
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
    others.any { other ->
        repeats(other) || proposal.splices.any { a -> other.proposal.splices.any { b -> a.start < b.end && b.start < a.end } }
    }

/** Whether two jobs made the same change. */
private fun Leaf.repeats(other: Leaf): Boolean = otherJob != other.otherJob && proposal.splices.any(other.proposal.splices::contains)

private fun String.with(leaves: List<Leaf>): String = applySplices(this, leaves.placed.map(PlacedSplice::splice))

private val List<Leaf>.placed
    get() =
        fold(emptyList<Leaf>()) { read, leaf ->
            val at = read.indexOfFirst(leaf::readsBefore).takeIf { it >= 0 } ?: read.size
            read.take(at) + leaf + read.drop(at)
        }.flatMap { leaf -> leaf.proposal.splices.map { PlacedSplice(it, leaf) } }
            .sortedWith(compareBy({ it.splice.start }, { it.splice.end }))

/** Reading order inside a job, landing order between jobs. */
private fun Leaf.readsBefore(landed: Leaf): Boolean =
    repeats(landed) || (otherJob == landed.otherJob && proposal.position < landed.proposal.position)

private data class PlacedSplice(
    val splice: Splice,
    val leaf: Leaf,
)

/** The splices of these edits that read before [edit]. */
private fun List<Leaf>.before(edit: PlacedSplice): List<Splice> =
    (this + edit.leaf)
        .placed
        .takeWhile { it != edit }
        .filter { it.leaf != edit.leaf }
        .map(PlacedSplice::splice)

/** This splice once [edits] are in place; null when they touch the same text. */
private fun Splice.after(edits: List<Splice>): Splice? {
    val (before, rest) = edits.partition { it.end <= start }
    val shift = before.sumOf { it.text.length - (it.end - it.start) }
    return copy(start = start + shift, end = end + shift).takeIf { rest.none { it.start < end } }
}
