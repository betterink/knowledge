package ink.knowledge.util.conversion

import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Route
import ink.knowledge.models.conversion.Routed
import ink.knowledge.models.conversion.Unresolved
import ink.knowledge.models.ink.Stroke
import ink.knowledge.util.conversion.proposal.compile

/** Compiles the first answer from these routes, in order, over [source]. */
internal suspend fun List<Route>.interpret(
    group: InkGroup,
    source: String,
    request: ConversionRequest,
): Routed =
    firstNotNullOfOrNull { route -> route.recognize(group).takeIf { it.isNotEmpty() }?.let { route.name to it } }
        ?.let { (name, interpretations) -> Routed(name, interpretations.compile(group, source, request)) }
        ?: Routed(null, Unresolved(group.strokes.map(Stroke::id)))
