package ink.knowledge.util.conversion.application

/** Markdown showing each version of a disputed region as literal text. */
internal fun ConflictComparison.companionNote(title: String): String {
    val versions = listOf("In the note" to current, "Not in the note" to proposed, "Before both edits" to base)
    val fence = generateSequence("~~~~") { "$it~" }.first { mark -> versions.none { mark in it.second } }
    return "Two edits of [[$title]] disagree. Changing this note does not resolve them.\n" +
        versions.joinToString("") { (name, text) ->
            "\n## $name\n\n${fence}markdown\n" + text + (if (text.isEmpty() || text.endsWith('\n')) "" else "\n") + "$fence\n"
        }
}
