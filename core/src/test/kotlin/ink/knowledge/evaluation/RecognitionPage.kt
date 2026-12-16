package ink.knowledge.evaluation

import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import java.awt.Font
import java.awt.font.FontRenderContext

internal const val RECOGNITION_SOURCE =
    "Review Thursday, ship Monday.\n\nShip Friday, review Friday.\n\n- [ ] Email Sam the draft\n\nNotes from the planning call.\n"

internal const val PAGE_WIDTH = 640.0
internal const val PAGE_HEIGHT = 470.0
internal const val COLUMN_LEFT = 60.0
internal const val COLUMN_WIDTH = 440.0
private const val FIRST_BASELINE = 90.0
private const val LINE_PITCH = 80.0
private const val TASK_MARKER = "- [ ] "
private const val BOX_SIZE = 18.0

internal val fontContext = FontRenderContext(null, true, true)
internal val pageFont = Font(Font.SANS_SERIF, Font.PLAIN, 22)
private val ascent = pageFont.getLineMetrics("Ag", fontContext).ascent.toDouble()
private val lineHeight = ascent + pageFont.getLineMetrics("Ag", fontContext).descent

/** A printed block's [text] from source offset [start]. */
internal data class PrintedLine(
    val text: String,
    val start: Int,
    val x: Double,
    val baseline: Double,
)

private val blocks = RECOGNITION_SOURCE.lines().filter(String::isNotBlank)

internal val printedLines: List<PrintedLine> =
    blocks.mapIndexed { row, block ->
        val marker = TASK_MARKER.takeIf(block::startsWith).orEmpty()
        PrintedLine(
            block.removePrefix(marker),
            RECOGNITION_SOURCE.indexOf(block) + marker.length,
            COLUMN_LEFT + if (marker.isEmpty()) 0.0 else BOX_SIZE + 8,
            FIRST_BASELINE + row * LINE_PITCH,
        )
    }

/** Words, gaps, task boxes, blocks and bands with printed bounds. */
internal val recognitionCandidates: List<TargetCandidate> =
    printedLines.flatMapIndexed { row, line ->
        val top = line.baseline - ascent
        val blockId = "block$row"
        val blockStart = RECOGNITION_SOURCE.indexOf(blocks[row])
        val task = blockStart < line.start

        fun candidate(
            id: String,
            kind: TargetKind,
            start: Int,
            markdown: String,
            rect: ContentRect,
        ) = TargetCandidate(id, blockId, kind, start, start + markdown.length, markdown, listOf(rect))

        val words =
            line.text.indices
                .filter { line.text[it].isLetterOrDigit() && (it == 0 || !line.text[it - 1].isLetterOrDigit()) }
                .flatMap { at ->
                    val word = line.text.substring(at).takeWhile(Char::isLetterOrDigit)
                    val left = line.x + width(line.text.take(at))
                    val right = left + width(word)
                    listOf(
                        candidate(
                            "word${line.start + at}",
                            TargetKind.WORD,
                            line.start + at,
                            word,
                            ContentRect(left, top, right - left, lineHeight),
                        ),
                        candidate(
                            "gap${line.start + at + word.length}",
                            TargetKind.GAP,
                            line.start + at + word.length,
                            "",
                            ContentRect(right, top, width(" "), lineHeight),
                        ),
                    )
                }
        val column = ContentRect(COLUMN_LEFT, top, COLUMN_WIDTH, lineHeight)
        val own =
            if (task) {
                candidate(
                    "box$row",
                    TargetKind.TASK_BOX,
                    blockStart + 2,
                    "[ ]",
                    ContentRect(COLUMN_LEFT, line.baseline - BOX_SIZE, BOX_SIZE, BOX_SIZE),
                )
            } else {
                candidate(
                    "band$row",
                    TargetKind.GAP,
                    line.start + line.text.length,
                    "",
                    ContentRect(COLUMN_LEFT, top + lineHeight, COLUMN_WIDTH, LINE_PITCH - lineHeight),
                )
            }
        words + own + candidate(blockId, TargetKind.BLOCK, blockStart, blocks[row], column)
    }

private fun width(text: String) = pageFont.getStringBounds(text, fontContext).width
