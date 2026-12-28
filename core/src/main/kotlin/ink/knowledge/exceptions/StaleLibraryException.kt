package ink.knowledge.exceptions

import ink.knowledge.models.library.LibraryFile

/** The library changed since the client read it; [current] is the live one. */
class StaleLibraryException(
    val current: LibraryFile,
) : RuntimeException("Library changed since it was read: ${current.path}")
