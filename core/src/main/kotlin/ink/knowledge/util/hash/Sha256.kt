package ink.knowledge.util.hash

import java.io.InputStream
import java.io.OutputStream
import java.security.DigestInputStream
import java.security.MessageDigest

/** Lowercase hex SHA-256 of [input]; the caller closes it. */
internal fun sha256(input: InputStream): String =
    MessageDigest
        .getInstance("SHA-256")
        .also { DigestInputStream(input, it).transferTo(OutputStream.nullOutputStream()) }
        .digest()
        .toHexString()

internal fun sha256(bytes: ByteArray): String = sha256(bytes.inputStream())
