package ink.knowledge.util.drawing

import java.util.Base64

private const val BYTE_CHAR = 0
private const val WIDE_CHAR = 1
private const val END = 2

/** Text that LZ-String's compressToBase64 packed, or null when corrupt. */
internal fun decompressFromBase64(packed: String): String? {
    val digits = packed.filterNot { it.isWhitespace() || it == '=' }
    return try {
        // LZ-String may pad with three '=', which Java rejects
        LzReader(Base64.getDecoder().decode(digits.padEnd((digits.length + 3) / 4 * 4, 'A'))).text()
    } catch (_: IllegalArgumentException) {
        null
    } catch (_: IndexOutOfBoundsException) {
        null
    }
}

private class LzReader(
    private val bytes: ByteArray,
) {
    private val entries = MutableList(END + 1) { "" }
    private var position = 0

    fun text(): String = generateSequence(next("")) { next(it) }.joinToString("")

    /** The entry after [previous], or null at the end marker. */
    private fun next(previous: String): String? {
        val entry =
            when (val code = bits(Int.SIZE_BITS - entries.size.countLeadingZeroBits())) {
                BYTE_CHAR -> char(Byte.SIZE_BITS)
                WIDE_CHAR -> char(Char.SIZE_BITS)
                END -> return null
                entries.size -> previous + previous[0]
                else -> entries[code]
            }
        if (previous.isNotEmpty()) entries += previous + entry[0]
        return entry
    }

    private fun char(width: Int): String = bits(width).toChar().toString().also { entries += it }

    /** The next [count] bits, least significant first. */
    private fun bits(count: Int): Int = (0 until count).fold(0) { value, shift -> value or (bit() shl shift) }

    private fun bit(): Int = (bytes[position / Byte.SIZE_BITS].toInt() shr (7 - position++ % Byte.SIZE_BITS)) and 1
}
