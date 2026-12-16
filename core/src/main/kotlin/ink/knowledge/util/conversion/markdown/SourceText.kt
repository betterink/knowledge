package ink.knowledge.util.conversion.markdown

internal fun Char.isHorizontalSpace() = this == ' ' || this == '\t'

internal fun String.isWordBefore(at: Int) = at > 0 && Character.isLetterOrDigit(codePointBefore(at))

internal fun String.isWordAt(at: Int) = at < length && Character.isLetterOrDigit(codePointAt(at))
