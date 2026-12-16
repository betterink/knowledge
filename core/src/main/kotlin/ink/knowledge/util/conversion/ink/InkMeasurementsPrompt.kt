package ink.knowledge.util.conversion.ink

import ink.knowledge.models.conversion.ink.GapMeasurement
import ink.knowledge.models.conversion.ink.InkMeasurements
import ink.knowledge.models.conversion.ink.StrokeMeasurement
import ink.knowledge.models.conversion.ink.TargetMeasurement
import java.util.Locale

/** Provides ink measurements (ie. stroke length, thickness, gap in between content)
 * So a model can cross-reference alongside images and potential candidates to make more informed, grounded decisions */
internal fun InkMeasurements.toPromptText(): String =
    buildList {
        addAll(
            listOf(
                this@toPromptText.lineHeight?.let { "line_height=${it.fixed()}; d and x_dist in line heights" }
                    ?: "line_height unknown; d and x_dist in content units",
                "box, len in content units, y down; t, gap in ms; y_off in candidate heights, positive is lower",
                "strokes in drawing order across groups; after names the stroke drawn before",
            ),
        )
        this@toPromptText.strokes.forEach { stroke ->
            add(stroke.line())
            stroke.sincePrevious?.let { add(it.line()) }
            stroke.targets.mapTo(this) { it.line() }
        }
        this@toPromptText.unmeasured.mapTo(this) { "stroke $it no samples" }
    }.joinToString("\n")

private fun StrokeMeasurement.line() =
    "stroke $strokeId group=$groupId box=${bounds.x.fixed()},${bounds.y.fixed()},${bounds.width.fixed()},${bounds.height.fixed()} " +
        "t=$startMs..$endMs len=${pathLength.fixed()} straight=${straightness?.fixed() ?: "-"}"

private fun TargetMeasurement.line() =
    "  near $candidateId ${coverage?.let { "x_cover=${it.fixed()}" } ?: "x_dist=${horizontalDistance.fixed()}"} " +
        "y_off=${verticalOffset.fixed()} inside=$inside d=${distance.fixed()}"

private fun GapMeasurement.line() = "  after $previousId gap=$gapMs d=${distance.fixed()}"

internal fun Double.fixed() = String.format(Locale.ROOT, "%.2f", this)
