package ink.knowledge.evaluation

import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.InsertBlock
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.WrapRange
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.hash.sha256
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.sin
import kotlin.random.Random

/** Bump when the page, a family or its jitter changes. */
internal const val RECOGNITION_GENERATOR_VERSION = 4

private const val THROUGH = 0.57
private const val BETWEEN = 0.75
private const val UNDER = 0.96
private const val CLEAR = 11.0
private val weekdays = listOf("Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday")
private val times = listOf("9am", "noon", "3pm", "10:30")
private val remarks = listOf("ask Sam", "check date", "too late")
private val additions = listOf("Book the room", "Call Sam first", "Budget is tight")
private val asides = listOf("Email", "draft", "Notes", "planning", "call")
private val neighbours = listOf("Email" to "Sam", "the" to "draft", "Notes" to "from", "planning" to "call")

/** Pen paths by part, and answers for their stroke IDs. */
private class Scene(
    val parts: List<List<List<Pair<Double, Double>>>>,
    val groups: List<List<Int>> = listOf(parts.indices.toList()),
    val mayAsk: Boolean = false,
    val pauses: List<Long> = emptyList(),
    val acceptable: (List<Set<String>>) -> List<ExpectedExplanation>,
)

/** A source range and the text that takes its place. */
private data class Change(
    val start: Int,
    val end: Int,
    val text: String,
)

private val families: List<Pair<String, Random.() -> Scene>> =
    listOf(
        "underline-time" to {
            val day = day()
            val time = times.random(this)
            Scene(listOf(line(day, UNDER), above(day, time)), mayAsk = true) { (mark, writing) ->
                listOf(
                    explained(listOf(day.followedBy(time)), InsertText(gapAfter(day), time) to mark + writing),
                    explained(
                        listOf(day.highlighted(), day.followedBy(time)),
                        WrapRange(day.id) to mark,
                        InsertText(gapAfter(day), time) to writing,
                    ),
                )
            }
        },
        "underline-weekday" to { day().let { replacing(it, otherThan(it), UNDER) } },
        "underline-questioned-word" to {
            val day = day()
            val text = "${otherThan(day)}?"
            Scene(listOf(line(day, UNDER), above(day, text)), mayAsk = true) { (mark, writing) ->
                listOf(
                    explained(listOf(day.becomes(text)), ReplaceRange(day.id, text) to mark + writing),
                    explained(commented(day, text), AddComment(day.id, text) to mark + writing),
                )
            }
        },
        "underline-remark" to {
            val day = day()
            val text = remarks.random(this)
            Scene(listOf(line(day, UNDER), above(day, text))) { (mark, writing) ->
                listOf(explained(commented(day, text), AddComment(day.id, text) to mark + writing))
            }
        },
        "between-line-word" to { day().let { replacing(it, otherThan(it), BETWEEN, mayAsk = true) } },
        "repeated-word" to { word("Friday", 1).let { replacing(it, otherThan(it), UNDER) } },
        "interleaved-highlight" to {
            val day = day()
            val text = otherThan(day)
            val aside = word(asides.random(this))
            Scene(listOf(line(day, UNDER), line(aside, UNDER), above(day, text))) { (mark, highlight, writing) ->
                listOf(
                    explained(
                        listOf(day.becomes(text), aside.highlighted()),
                        ReplaceRange(day.id, text) to mark + writing,
                        WrapRange(aside.id) to highlight,
                    ),
                )
            }
        },
        "two-groups" to { day().let { replacing(it, otherThan(it), UNDER, groups = listOf(listOf(0), listOf(1))) } },
        "matching-stars" to {
            val day = day()
            val text = remarks.random(this)
            val corner = day.bounds.single().let { it.x + it.width + 4 to it.y - 3 }
            val foot = COLUMN_LEFT + nextDouble(0.0, 80.0) to PAGE_HEIGHT - nextDouble(40.0, 55.0)
            val parts = listOf(listOf(star(corner)), listOf(star(foot)), handwriting(text, foot.first + 14, foot.second + 8))
            Scene(parts) { ids ->
                listOf(
                    explained(commented(day, text), AddComment(day.id, text) to ids.flatten().toSet()),
                    explained(
                        listOf(Change(day.end, day.end, "[^1]"), defined(text)),
                        Footnote(day.id, text) to ids.flatten().toSet(),
                    ),
                )
            }
        },
        "swap-loop" to {
            val (first, second) = neighbours.random(this).let { (a, b) -> word(a).bounds.single() to word(b).bounds.single() }
            val span = second.x + second.width - first.x
            val middle = first.y + first.height * THROUGH
            unresolved(path(List(25) { first.x + span * it / 24 to middle - first.height * 0.9 * sin(2 * PI * it / 24) }))
        },
        "margin-doodle" to {
            val centre = COLUMN_LEFT + COLUMN_WIDTH + nextDouble(50.0, 90.0) to nextDouble(80.0, PAGE_HEIGHT - 80)
            unresolved(path(List(40) { centre.first + it * 0.6 * cos(it * 0.5) to centre.second + it * 0.6 * sin(it * 0.5) }))
        },
        "strike-word" to { day().let { replacing(it, otherThan(it), THROUGH) } },
        "scribble" to {
            val target = (listOf("draft", "planning", "call").map(::word) + days).random(this)
            val box = target.bounds.single()
            val zigzag = List(24) { box.x + box.width * it / 23 to box.y + box.height * if (it % 2 == 0) 0.15 else 0.95 }
            Scene(listOf(listOf(path(zigzag)))) { (mark) ->
                listOf(explained(listOf(Change(target.start - 1, target.end, "")), DeleteRange(target.id) to mark))
            }
        },
        "underline" to {
            val target = (asides.map(::word) + days).random(this)
            Scene(listOf(line(target, UNDER))) { (mark) -> listOf(explained(listOf(target.highlighted()), WrapRange(target.id) to mark)) }
        },
        "gap-writing" to {
            val band = recognitionCandidates.filter { it.id.startsWith("band") }.take(2).random(this)
            val area = band.bounds.single()
            val text = additions.random(this)
            Scene(listOf(handwriting(text, area.x + nextDouble(0.0, 80.0), area.y + area.height * 0.6 + jitter(4.0)))) { (writing) ->
                listOf(explained(listOf(afterBlock(band, text)), InsertBlock(band.id, text) to writing))
            }
        },
        "task-tick" to {
            Scene(listOf(tick())) { (mark) -> listOf(explained(listOf(taskBox.becomes("[x]")), ToggleTask(taskBox.id) to mark)) }
        },
        "replace-and-highlight" to {
            val day = day()
            val text = otherThan(day)
            val aside = word(asides.random(this))
            Scene(listOf(line(day, THROUGH), above(day, text), line(aside, UNDER))) { (mark, writing, highlight) ->
                listOf(
                    explained(
                        listOf(day.becomes(text), aside.highlighted()),
                        ReplaceRange(day.id, text) to mark + writing,
                        WrapRange(aside.id) to highlight,
                    ),
                )
            }
        },
        "circle-word" to {
            val target = (asides.map(::word) + days).random(this)
            Scene(listOf(circle(target))) { (mark) -> listOf(explained(listOf(target.highlighted()), WrapRange(target.id) to mark)) }
        },
        "circle-then-word" to {
            val day = day()
            val text = otherThan(day)
            Scene(listOf(circle(day), above(day, text, CLEAR))) { (mark, writing) ->
                listOf(explained(listOf(day.becomes(text)), ReplaceRange(day.id, text) to mark + writing))
            }
        },
        "late-word" to {
            val day = day()
            val text = otherThan(day)
            Scene(listOf(circle(day), tick(), above(day, text, CLEAR)), pauses = listOf(0, pause(), pause())) { (mark, tick, writing) ->
                listOf(
                    explained(
                        listOf(day.becomes(text), taskBox.becomes("[x]")),
                        ReplaceRange(day.id, text) to mark + writing,
                        ToggleTask(taskBox.id) to tick,
                    ),
                )
            }
        },
        "late-word-groups" to {
            val day = day()
            val text = otherThan(day)
            val aside = word(asides.random(this))
            val parts = listOf(circle(day), line(aside, UNDER), above(day, text, CLEAR))
            Scene(parts, listOf(listOf(0), listOf(1), listOf(2)), pauses = listOf(0, pause(), pause())) { (mark, highlight, writing) ->
                listOf(replacedBeside(day, text, mark + writing, aside, highlight))
            }
        },
        "distant-word-connector" to {
            val day = day()
            val text = otherThan(day)
            val writing = apart(day, text)
            Scene(listOf(circle(day), writing, connector(writing, day))) { ids ->
                listOf(explained(listOf(day.becomes(text)), ReplaceRange(day.id, text) to ids.flatten().toSet()))
            }
        },
        "distant-word" to {
            val day = day()
            val text = otherThan(day)
            Scene(listOf(circle(day), apart(day, text)), mayAsk = true) { (mark, writing) ->
                listOf(
                    explained(listOf(day.becomes(text)), ReplaceRange(day.id, text) to mark + writing),
                    explained(listOf(day.highlighted()), WrapRange(day.id) to mark).copy(unresolvedStrokeIds = writing),
                )
            }
        },
        "two-marks-one-word" to {
            val (day, other) = neighbouringDays.random(this).toList().shuffled(this)
            val text = otherThan(day)
            Scene(listOf(circle(day), circle(other), above(day, text, CLEAR))) { (mark, highlight, writing) ->
                listOf(replacedBeside(day, text, mark + writing, other, highlight))
            }
        },
        "two-marks-between" to {
            val (left, right) = neighbouringDays.random(this)
            val text = (weekdays - left.markdown - right.markdown).random(this)
            Scene(listOf(circle(left), circle(right), between(left, right, text)), mayAsk = true) { (first, second, writing) ->
                listOf(
                    replacedBeside(left, text, first + writing, right, second),
                    replacedBeside(right, text, second + writing, left, first),
                    explained(
                        listOf(left.becomes(text)),
                        ReplaceRange(left.id, text) to first + writing,
                    ).copy(unresolvedStrokeIds = second),
                    explained(
                        listOf(right.becomes(text)),
                        ReplaceRange(right.id, text) to second + writing,
                    ).copy(unresolvedStrokeIds = first),
                )
            }
        },
        "word-then-strike" to {
            val day = day()
            val text = otherThan(day)
            Scene(listOf(above(day, text), line(day, THROUGH)), pauses = listOf(0, pause())) { (writing, mark) ->
                listOf(explained(listOf(day.becomes(text)), ReplaceRange(day.id, text) to mark + writing))
            }
        },
        "late-second-strike" to {
            val (gone, day) = days.shuffled(this)
            val text = otherThan(day)
            Scene(listOf(line(gone, THROUGH), line(day, THROUGH), above(day, text)), pauses = listOf(0, pause())) { (cut, mark, writing) ->
                listOf(
                    explained(
                        listOf(Change(gone.start - 1, gone.end, ""), day.becomes(text)),
                        DeleteRange(gone.id) to cut,
                        ReplaceRange(day.id, text) to mark + writing,
                    ),
                )
            }
        },
        "circle-then-tick" to {
            val target = (asides.map(::word) + days).random(this)
            Scene(listOf(circle(target), tick()), pauses = listOf(0, pause())) { (mark, tick) ->
                listOf(
                    explained(
                        listOf(target.highlighted(), taskBox.becomes("[x]")),
                        WrapRange(target.id) to mark,
                        ToggleTask(taskBox.id) to tick,
                    ),
                )
            }
        },
        "lines-below" to {
            val band = recognitionCandidates.last { it.id.startsWith("band") }
            val (upper, lower) = additions.shuffled(this)
            val left = COLUMN_LEFT + nextDouble(0.0, 80.0)
            val parts =
                listOf(lower to PAGE_HEIGHT - 40, upper to PAGE_HEIGHT - 90).map { (text, y) ->
                    handwriting(
                        text,
                        left,
                        y + jitter(4.0),
                    )
                }
            Scene(parts, listOf(listOf(0), listOf(1)), pauses = listOf(0, pause())) { (last, first) ->
                listOf(
                    explained(
                        listOf(afterBlock(band, upper, "", lower)),
                        InsertBlock(band.id, upper) to first,
                        InsertBlock(band.id, lower) to last,
                    ),
                )
            }
        },
        "move-arrow" to {
            val moved = days.take(2).random(this)
            val from = moved.bounds.single().let { it.x + it.width / 2 to it.y + it.height + 4 }
            val to =
                days
                    .drop(2)
                    .random(this)
                    .bounds
                    .single()
                    .let { it.x + it.width + 3 to it.y - 2 }
            val head = listOf(to.first - 7 to to.second - 6, to, to.first + 7 to to.second - 6)
            Scene(listOf(circle(moved) + listOf(path(listOf(from, to)), path(head)))) { (strokes) ->
                listOf(ExpectedExplanation(emptyList(), strokes, RECOGNITION_SOURCE))
            }
        },
    )

/** [perFamily] cases of every family, reproducible from [seed]. */
internal fun recognitionCases(
    seed: Long,
    perFamily: Int,
): List<RecognitionCase> =
    Random(seed).let { random ->
        families.flatMap { (family, make) ->
            List(perFamily) { index ->
                val scene = random.make()
                val strokes = inked(scene.parts, random.nextLong(600_000), scene.pauses)
                val groups = scene.groups.mapIndexed { group, parts -> inkGroup("group$group", parts.flatMap(strokes::get)) }
                RecognitionCase(
                    family,
                    RecognitionTag.families.getValue(family),
                    RECOGNITION_SOURCE,
                    ConversionRequest("$family-$index", "Recognition.md", sha256(RECOGNITION_SOURCE.encodeToByteArray()), groups),
                    RecognitionAnswer(scene.acceptable(strokes.map { it.map(Stroke::id).toSet() }), scene.mayAsk),
                )
            }
        }
    }

private val days = listOf(word("Thursday"), word("Monday"), word("Friday"), word("Friday", 1))

private val neighbouringDays = listOf(days[0] to days[1], days[2] to days[3])
private val taskBox = recognitionCandidates.single { it.kind == TargetKind.TASK_BOX }

private fun Random.day() = days.random(this)

private fun Random.pause() = nextLong(20_000, 180_000)

private fun Random.otherThan(day: TargetCandidate) = (weekdays - day.markdown).random(this)

private fun word(
    text: String,
    occurrence: Int = 0,
) = recognitionCandidates.filter { it.kind == TargetKind.WORD && it.markdown == text }[occurrence]

private fun gapAfter(word: TargetCandidate) = recognitionCandidates.single { it.kind == TargetKind.GAP && it.start == word.end }.id

/** A line across [word] with replacement [text] above. */
private fun Random.replacing(
    word: TargetCandidate,
    text: String,
    height: Double,
    mayAsk: Boolean = false,
    groups: List<List<Int>> = listOf(listOf(0, 1)),
) = Scene(listOf(line(word, height), above(word, text)), groups, mayAsk) { (mark, writing) ->
    listOf(explained(listOf(word.becomes(text)), ReplaceRange(word.id, text) to mark + writing))
}

private fun unresolved(doodle: List<Pair<Double, Double>>) =
    Scene(listOf(listOf(doodle))) { (strokes) -> listOf(ExpectedExplanation(emptyList(), strokes, RECOGNITION_SOURCE)) }

/** [word] replaced by [text] and [other] highlighted. */
private fun replacedBeside(
    word: TargetCandidate,
    text: String,
    strokes: Set<String>,
    other: TargetCandidate,
    highlight: Set<String>,
) = explained(listOf(word.becomes(text), other.highlighted()), ReplaceRange(word.id, text) to strokes, WrapRange(other.id) to highlight)

/** First-group edits with their strokes, and the note after [changes]. */
private fun explained(
    changes: List<Change>,
    vararg edits: Pair<Operation, Set<String>>,
) = ExpectedExplanation(
    edits.map { (operation, strokes) -> ExpectedEdit("group0", operation, strokes) },
    emptySet(),
    changes.sortedByDescending { it.start }.fold(
        RECOGNITION_SOURCE,
    ) { note, change -> note.replaceRange(change.start, change.end, change.text) },
)

private fun TargetCandidate.becomes(text: String) = Change(start, end, text)

private fun TargetCandidate.highlighted() = becomes("==$markdown==")

private fun TargetCandidate.followedBy(text: String) = Change(end, end, " $text")

/** [word] highlighted with a footnote holding [text]. */
private fun commented(
    word: TargetCandidate,
    text: String,
) = listOf(word.becomes("==${word.markdown}==[^1]"), defined(text))

/** The first footnote of the note, holding [text]. */
private fun defined(text: String) = RECOGNITION_SOURCE.length.let { Change(it, it, "\n[^1]: $text\n") }

/** [lines] as their own block after the block holding [target]. */
private fun afterBlock(
    target: TargetCandidate,
    vararg lines: String,
) = (RECOGNITION_SOURCE.indexOf('\n', target.end) + 1).let { at -> Change(at, at, "\n" + lines.joinToString("") { "$it\n" }) }

private fun Random.line(
    word: TargetCandidate,
    height: Double,
): List<List<Pair<Double, Double>>> {
    val box = word.bounds.single()
    val y = box.y + box.height * height + jitter(0.8)
    return listOf(path(listOf(box.x - 2 + jitter(2.0) to y, box.x + box.width + 2 + jitter(2.0) to y + jitter(1.5))))
}

/** [text] above [word], raised a further [lift]. */
private fun Random.above(
    word: TargetCandidate,
    text: String,
    lift: Double = 0.0,
) = word.bounds.single().let { handwriting(text, it.x + jitter(6.0), it.y - lift - nextDouble(4.0, 9.0)) }

/** [text] above the line, between [left] and [right]. */
private fun Random.between(
    left: TargetCandidate,
    right: TargetCandidate,
    text: String,
) = left.bounds.single().let {
    val middle = (it.x + it.width + right.bounds.single().x) / 2
    handwriting(text, middle - text.length * 6.5 + jitter(6.0), it.y - CLEAR - nextDouble(4.0, 9.0))
}

/** [text] right of the print, one line below [word]. */
private fun Random.apart(
    word: TargetCandidate,
    text: String,
) = word.bounds.single().let {
    handwriting(text, COLUMN_LEFT + COLUMN_WIDTH - nextDouble(40.0, 70.0), it.y + it.height + nextDouble(60.0, 75.0))
}

/** A line from the left of [writing] to under [word]. */
private fun Random.connector(
    writing: List<List<Pair<Double, Double>>>,
    word: TargetCandidate,
) = word.bounds.single().let { box ->
    val from = writing.flatten().minBy { it.first }
    listOf(path(listOf(from.first - 5 to from.second, box.x + box.width * 0.75 to box.y + box.height + 3)))
}

/** A closed loop around [word] with a short overlap. */
private fun Random.circle(word: TargetCandidate): List<List<Pair<Double, Double>>> {
    val box = word.bounds.single()
    val wide = box.width / 2 + nextDouble(4.0, 7.0)
    val high = box.height / 2 + nextDouble(2.0, 4.0)
    val from = nextDouble(2 * PI)
    return listOf(
        path(
            List(75) { from + 2 * PI * it / 72 }.map { box.x + box.width / 2 + wide * cos(it) to box.y + box.height / 2 + high * sin(it) },
        ),
    )
}

private fun Random.tick() =
    taskBox.bounds.single().let { area ->
        listOf(path(listOf(0.2 to 0.5, 0.4 to 0.8, 0.85 to 0.2).map { (x, y) -> area.x + area.width * x to area.y + area.height * y }))
    }

private fun Random.star(centre: Pair<Double, Double>): List<Pair<Double, Double>> =
    nextDouble(5.0, 7.0).let { radius ->
        path(List(6) { centre.first + radius * sin(it * 4 * PI / 5) to centre.second - radius * cos(it * 4 * PI / 5) })
    }
