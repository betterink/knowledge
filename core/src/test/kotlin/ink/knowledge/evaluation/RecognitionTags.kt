package ink.knowledge.evaluation

/** What a family declares; its request cannot show it. */
internal enum class RecognitionTag(
    val facet: String,
) {
    CURSIVE("style"),
    PRINT("style"),
    MIXED("style"),
    CRAMPED("style"),
    SHAKY("style"),
    RETRACED("style"),
    UNDERLINE("mark"),
    STRIKE("mark"),
    MIDLINE("mark"),
    CIRCLE("mark"),
    SCRIBBLE("mark"),
    STAR("mark"),
    TICK("mark"),
    DOODLE("mark"),
    ABOVE("writing"),
    APART("writing"),
    BETWEEN("writing"),
    GAP("writing"),
    FOOT("writing"),
    CONNECTOR("link"),
    SYMBOLS("link"),
    PAUSE("timing"),
    INTERLEAVED("timing"),
    WRITING_FIRST("timing"),
    UNSUPPORTED("support"),
    ;

    companion object {
        /** Every family's declared tags. */
        val families: Map<String, Set<RecognitionTag>> =
            mapOf(
                "underline-time" to setOf(UNDERLINE, ABOVE),
                "underline-weekday" to setOf(UNDERLINE, ABOVE),
                "underline-questioned-word" to setOf(UNDERLINE, ABOVE),
                "underline-remark" to setOf(UNDERLINE, ABOVE),
                "between-line-word" to setOf(MIDLINE, ABOVE),
                "repeated-word" to setOf(UNDERLINE, ABOVE),
                "interleaved-highlight" to setOf(UNDERLINE, ABOVE, INTERLEAVED),
                "two-groups" to setOf(UNDERLINE, ABOVE),
                "matching-stars" to setOf(STAR, FOOT, SYMBOLS),
                "swap-loop" to setOf(DOODLE, UNSUPPORTED),
                "margin-doodle" to setOf(DOODLE),
                "strike-word" to setOf(STRIKE, ABOVE),
                "scribble" to setOf(SCRIBBLE),
                "underline" to setOf(UNDERLINE),
                "gap-writing" to setOf(GAP),
                "task-tick" to setOf(TICK),
                "replace-and-highlight" to setOf(STRIKE, UNDERLINE, ABOVE),
                "circle-word" to setOf(CIRCLE),
                "circle-then-word" to setOf(CIRCLE, ABOVE),
                "late-word" to setOf(CIRCLE, TICK, ABOVE, PAUSE, INTERLEAVED),
                "late-word-groups" to setOf(CIRCLE, UNDERLINE, ABOVE, PAUSE, INTERLEAVED),
                "distant-word-connector" to setOf(CIRCLE, APART, CONNECTOR),
                "distant-word" to setOf(CIRCLE, APART),
                "two-marks-one-word" to setOf(CIRCLE, ABOVE),
                "two-marks-between" to setOf(CIRCLE, BETWEEN),
                "word-then-strike" to setOf(STRIKE, ABOVE, PAUSE, WRITING_FIRST),
                "late-second-strike" to setOf(STRIKE, ABOVE, PAUSE),
                "circle-then-tick" to setOf(CIRCLE, TICK, PAUSE),
                "lines-below" to setOf(GAP, PAUSE),
                "move-arrow" to setOf(CIRCLE, CONNECTOR, UNSUPPORTED),
            )
    }
}

/** Declared then derived tags as `facet:value`, sorted. */
internal fun RecognitionCase.tags(): List<String> =
    (
        declared.map { "${it.facet}:${it.name.lowercase()}" } +
            listOfNotNull(origin?.let { "origin:$it" }) +
            expected().flatten().map { "operation:${it.operation}" } +
            "groups:${if (groups().size > 1) "several" else "one"}" +
            "intent:${if (answer.mayAsk) "may_ask" else "clear"}" +
            "edits:${listOf("none", "one").getOrElse(
                answer.acceptable
                    .first()
                    .edits.size,
            ) { "several" }}"
    ).distinct().sorted()
