package ink.knowledge.models.conversion

/** A named recognition step; an empty answer passes the group on. */
internal class Route(
    val name: String,
    val recognize: suspend (InkGroup) -> List<Interpretation>,
)

/** A group's outcome and the route that answered it, if any. */
internal data class Routed(
    val route: String?,
    val outcome: GroupOutcome,
)
