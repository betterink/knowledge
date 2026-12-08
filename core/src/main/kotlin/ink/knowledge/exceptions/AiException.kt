package ink.knowledge.exceptions

class AiException(
    val status: Int,
    message: String,
    cause: Throwable? = null,
) : RuntimeException(message, cause)
