package ink.knowledge.util.vault

/** The note's text, or null when its bytes are not valid UTF-8. */
internal fun ByteArray.decodeNoteOrNull(): String? =
    try {
        decodeToString(throwOnInvalidSequence = true)
    } catch (_: CharacterCodingException) {
        null
    }
