package ink.knowledge.exceptions

import ink.knowledge.models.drawing.DrawingScene

/** The drawing changed since the client read it; [current] is the live one. */
class StaleDrawingException(
    val current: DrawingScene,
) : RuntimeException("Drawing changed since it was read: ${current.path}")
