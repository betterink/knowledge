package ink.knowledge.models.conversion

/** New lines go at line start [at], each led by [prefix]; a null prefix sets them apart as top-level blocks. */
internal data class Placement(
    val at: Int,
    val prefix: String?,
)
