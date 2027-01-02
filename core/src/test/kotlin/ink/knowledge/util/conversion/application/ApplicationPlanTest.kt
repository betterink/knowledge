package ink.knowledge.util.conversion.application

import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Splice
import ink.knowledge.util.conversion.markdown.applySplices
import java.nio.charset.CharacterCodingException
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class ApplicationPlanTest {
    private val tasks = "- [ ] ship\n- [ ] test\n- [ ] deploy\n"
    private val ship = tick("ship")
    private val test = tick("test")
    private val deploy = tick("deploy")

    @Test
    fun appliesTheReviewedSplicesExactlyWhenTheNoteIsUnchanged() {
        assertEquals(ApplicationPlan(ticked("ship", "test"), listOf(ship, test), emptyList(), emptyList()), plan(listOf(ship, test)))
    }

    @Test
    fun keepsAnExternalUndoOfAPublishedEdit() {
        assertEquals(ticked("test"), plan(listOf(test), published = listOf(ship)).source)
        assertEquals(ticked("ship", "test"), plan(listOf(test), ticked("ship"), listOf(ship)).source)
    }

    @Test
    fun landsADelayedEditAroundDesktopChanges() {
        val desktop = "# Today\n" + tasks.replace("deploy", "release")
        assertEquals("# Today\n" + ticked("ship").replace("deploy", "release"), plan(listOf(ship), desktop).source)
    }

    @Test
    fun holdsOnlyTheDisputedEditOfABatch() {
        val desktop = tasks.replace("test", "verify")
        val result = plan(listOf(ship, test, deploy), desktop)
        assertEquals(ticked("ship", "deploy").replace("test", "verify"), result.source)
        assertEquals(listOf(ship, deploy), result.applied)
        val held = result.held.single()
        assertEquals(listOf(test), held.leaves)
        assertEquals(
            listOf("- [ ] test\n", "- [x] test\n", "- [ ] verify\n"),
            held.conflicts.single().run { listOf(base, proposed, current) },
        )
    }

    @Test
    fun neverSplitsAMove() {
        val end = tasks.length
        val move = leaf("move", Splice(0, 11, ""), Splice(end, end, "- [ ] ship\n"))
        val desktop = tasks.replace("ship", "sail")
        val result = plan(listOf(move), desktop)
        assertEquals(desktop, result.source)
        assertEquals(listOf(listOf(move)), result.held.map(HeldEdits::leaves))
    }

    @Test
    fun holdsEditsSharingStrokesOrTouchingRangesTogether() {
        val desktop = tasks.replace("test", "verify")
        val shared = test.copy(proposal = test.proposal.copy(strokeIds = ship.proposal.strokeIds))
        assertEquals(listOf(listOf(ship, shared)), plan(listOf(ship, shared), desktop).held.map(HeldEdits::leaves))
        val touching = leaf("touching", Splice(11, 11, "new\n"))
        val head = leaf("head", Splice(0, 11, "- [ ] sail\n"))
        val disputed = plan(listOf(head, touching), tasks.replace("ship", "row"))
        assertEquals(listOf(listOf(head, touching)), disputed.held.map(HeldEdits::leaves))
    }

    @Test
    fun fillsAnEmptyNoteOneAcceptedLineAtATime() {
        val lines =
            listOf("one\n", "\ntwo\n").mapIndexed { at, text ->
                leaf(text, Splice(0, 0, text)).run { copy(proposal = proposal.copy(position = at)) }
            }
        val (one, two) = lines
        val first = planApplication("", emptyList(), listOf(one), ByteArray(0))
        assertEquals("one\n", first.source)
        assertEquals("one\n\ntwo\n", planApplication("", listOf(one), listOf(two), first.source.encodeToByteArray()).source)
        assertEquals("one\n\ntwo\n", planApplication("", emptyList(), lines, ByteArray(0)).source)
    }

    @Test
    fun acknowledgesAnEditTheNoteAlreadyContains() {
        val result = plan(listOf(ship, test), ticked("ship"))
        assertEquals(ApplicationPlan(ticked("ship", "test"), listOf(test), listOf(ship), emptyList()), result)
    }

    @Test
    fun appliesTwoEditsOfOneLine() {
        val word = leaf("word", Splice(6, 10, "sail"))
        assertEquals(ticked("ship").replace("ship", "sail"), plan(listOf(ship, word)).source)
    }

    @Test
    fun holdsAnEditOverlappingAPublishedOne() {
        val published = leaf("published", Splice(6, 10, "sail"))
        val rewrite = leaf("rewrite", Splice(2, 10, "row"))
        val result = plan(listOf(rewrite), tasks.replace("ship", "sail"), listOf(published))
        assertEquals(listOf(rewrite), result.held.single().leaves)
        assertEquals(tasks.replace("[ ] ship", "row"), plan(listOf(rewrite), tasks, listOf(published)).source)
    }

    @Test
    fun insertsBesideAPublishedReplacementAtTheSameOffset() {
        val insert = leaf("insert", Splice(2, 2, "now "))
        assertEquals("- now [x] ship\n", plan(listOf(insert), ticked("ship"), listOf(ship)).source.lines().first() + "\n")
    }

    @Test
    fun keepsLinesAtOneOffsetInReadingOrderHoweverTheyAreAccepted() {
        val written = tasks + "\none\n" + "\ntwo\n" + "\nthree\n"
        val (one, two, three) = listOf("one", "two", "three").mapIndexed { at, text -> line(at, text) }
        assertEquals(written, plan(listOf(three, one, two)).source)
        listOf(listOf(one, two, three), listOf(three, two, one), listOf(two, three, one)).forEach { order ->
            val note =
                order.foldIndexed(tasks) { at, note, next ->
                    val earlier = order.take(at)
                    plan(listOf(next), note, earlier).source.also { source ->
                        val splices = checkNotNull(publishedSplices(tasks, earlier, listOf(next), note, source))
                        assertEquals(source, applySplices(note, splices))
                    }
                }
            assertEquals(written, note)
        }
    }

    @Test
    fun placesARepeatedLineWhereItWasWritten() {
        val (first, second) = listOf(line(0, "same"), line(1, "same"))
        val note = plan(listOf(second)).source
        val both = plan(listOf(first), note, listOf(second)).source
        assertEquals(
            listOf(Splice(tasks.length, tasks.length, "\nsame\n")),
            publishedSplices(tasks, listOf(second), listOf(first), note, both),
        )
    }

    @Test
    fun holdsTheLaterOfTwoOverlappingEdits() {
        val line = leaf("line", Splice(0, 11, ""))
        val result = plan(listOf(ship, line, test))
        assertEquals(ticked("ship", "test"), result.source)
        assertEquals(listOf(ship, test) to listOf(line), result.applied to result.held.single().leaves)
    }

    @Test
    fun holdsAnEditOverlappingTheFirstOfTwoTouchingEdits() {
        val line = leaf("line", Splice(0, 11, ""))
        val touching = leaf("touching", Splice(5, 5, " now"))
        val result = plan(listOf(ship, line, touching))
        assertEquals(listOf(ship, touching) to listOf(listOf(line)), result.applied to result.held.map(HeldEdits::leaves))
    }

    @Test
    fun holdsAnEditOverlappingTheFirstOfTwoEditsSharingStrokes() {
        val line = leaf("line", Splice(0, 11, ""))
        val shared = test.copy(proposal = test.proposal.copy(strokeIds = ship.proposal.strokeIds))
        val result = plan(listOf(ship, line, shared))
        assertEquals(listOf(ship, shared) to listOf(listOf(line)), result.applied to result.held.map(HeldEdits::leaves))
    }

    @Test
    fun countsAnEditReviewedTwiceOnce() {
        val again = ship.copy(editId = "again")
        val result = plan(listOf(ship, again, test))
        assertEquals(ApplicationPlan(ticked("ship", "test"), listOf(ship, test), listOf(again), emptyList()), result)
        val next = plan(listOf(deploy), result.source, listOf(ship, again, test))
        val splices = publishedSplices(tasks, listOf(ship, again, test), listOf(deploy), result.source, next.source)
        assertEquals(next.source, applySplices(result.source, checkNotNull(splices)))
    }

    @Test
    fun plansJobsCapturedApartIntoOneNote() {
        val later = "# Today\n" + ticked("deploy")
        val row = later.indexOf("[ ] test")
        val jobs =
            listOf(
                JobEdits("early", tasks, listOf(deploy), listOf(ship, line(0, "same"))),
                JobEdits("late", later, emptyList(), listOf(leaf("late", Splice(row, row + 3, "[x]")), leaf("title", Splice(2, 7, "Now")))),
            )
        val plans = planApplications(jobs, later.encodeToByteArray())
        val written = "# Now\n" + ticked("ship", "test", "deploy") + "\nsame\n"
        assertEquals(written, plans.last().source)
        assertEquals(listOf(listOf("ship", "same0"), listOf("late", "title")), plans.map { plan -> plan.applied.map(Leaf::editId) })
        assertEquals(
            listOf(Splice(2, 7, "Now"), Splice(10, 13, "[x]"), Splice(row, row + 3, "[x]"), Splice(later.length, later.length, "\nsame\n")),
            publishedSplices(jobs, later, written),
        )
    }

    @Test
    fun appliesEditsOfTwoJobsOnOneLine() {
        val jobs = jobs(ship, leaf("word", Splice(6, 10, "sail")))
        val plans = planApplications(jobs, tasks.encodeToByteArray())
        assertEquals(ticked("ship").replace("ship", "sail"), plans.last().source)
        assertEquals(jobs.map { it.selected }, plans.map { it.applied })
        assertEquals(listOf(Splice(2, 5, "[x]"), Splice(6, 10, "sail")), publishedSplices(jobs, tasks, plans.last().source))
    }

    @Test
    fun appliesJobsCapturedApartToOneLine() {
        val later = "# Today\n$tasks"
        val early = JobEdits("early", tasks, emptyList(), listOf(ship))
        val late = JobEdits("late", later, emptyList(), listOf(leaf("word", Splice(14, 18, "sail"))))
        listOf(listOf(early, late), listOf(late, early)).forEach { jobs ->
            val plans = planApplications(jobs, later.encodeToByteArray())
            assertEquals("# Today\n" + ticked("ship").replace("ship", "sail"), plans.last().source)
        }
    }

    @Test
    fun holdsALaterJobsOverlapAndCountsItsRepeatOnce() {
        val rewrite = leaf("rewrite", Splice(2, 10, "row"))
        val again = ship.copy(editId = "again")
        val plans = planApplications(jobs(ship, leaf("word", Splice(6, 10, "sail")), rewrite, again), tasks.encodeToByteArray())
        assertEquals(ticked("ship").replace("ship", "sail"), plans.last().source)
        assertEquals(listOf(rewrite), plans[2].held.single().leaves)
        assertEquals(listOf(again), plans[3].satisfied)
    }

    @Test
    fun holdsAJobsEditBesideAnOutsideChangeAnotherJobAlsoProposed() {
        val word = leaf("word", Splice(6, 10, "sail"))
        val plans = planApplications(jobs(ship, word), ticked("ship").encodeToByteArray())
        assertEquals(ticked("ship"), plans.last().source)
        assertEquals(
            listOf(ship) to listOf(word),
            plans.first().satisfied to
                plans
                    .last()
                    .held
                    .single()
                    .leaves,
        )
    }

    @Test
    fun keepsTheLinesOfEachJobTogetherAtOneOffset() {
        val jobs =
            listOf(listOf(line(0, "one"), line(1, "two")), listOf(line(0, "three"), line(1, "four")), listOf(line(0, "one")))
                .mapIndexed { at, lines -> JobEdits("$at", tasks, emptyList(), lines) }
        val plans = planApplications(jobs, tasks.encodeToByteArray())
        assertEquals("$tasks\none\n\ntwo\n\nthree\n\nfour\n", plans.last().source)
        assertEquals(jobs.last().selected, plans.last().satisfied)
    }

    @Test
    fun rejectsACurrentNoteThatIsNotUtf8() {
        assertFailsWith<CharacterCodingException> { planApplication(tasks, emptyList(), listOf(ship), byteArrayOf(-1)) }
    }

    private fun plan(
        selected: List<Leaf>,
        current: String = tasks,
        published: List<Leaf> = emptyList(),
    ) = planApplication(tasks, published, selected, current.encodeToByteArray())

    /** One job for each edit, all captured from [tasks]. */
    private fun jobs(vararg edits: Leaf) = edits.map { JobEdits(it.editId, tasks, emptyList(), listOf(it)) }

    private fun tick(label: String) = tasks.indexOf("[ ] $label").let { leaf(label, Splice(it, it + 3, "[x]")) }

    private fun line(
        position: Int,
        text: String,
    ) = leaf("$text$position", Splice(tasks.length, tasks.length, "\n$text\n")).let {
        it.copy(proposal = it.proposal.copy(position = position))
    }

    private fun leaf(
        id: String,
        vararg splices: Splice,
    ) = Leaf(id, Proposal(id, "base", listOf("$id-stroke"), splices.toList(), "result", emptyList()), false)

    private fun ticked(vararg labels: String) = labels.fold(tasks) { note, label -> note.replace("[ ] $label", "[x] $label") }
}

/** The edits of one job on their own. */
internal fun publishedSplices(
    captured: String,
    published: List<Leaf>,
    applied: List<Leaf>,
    expected: String,
    candidate: String,
) = publishedSplices(listOf(JobEdits("job", captured, published, applied)), expected, candidate)
