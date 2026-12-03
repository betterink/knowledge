package ink.knowledge.service.base

import ink.knowledge.models.base.Dataview
import ink.knowledge.models.page.DateValue
import ink.knowledge.models.page.LinkValue
import ink.knowledge.models.page.ListValue
import ink.knowledge.models.page.NullValue
import ink.knowledge.models.page.TextValue
import ink.knowledge.service.page.FrontmatterParser
import kotlinx.serialization.json.Json
import java.security.MessageDigest
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNull
import kotlin.test.assertTrue

class BaseEvaluatorTest {
    private val pages =
        mapOf(
            "Home.md" to "urgent: 3\nfocus: Doing",
            "Other.md" to "",
            "Notes/Idea.md" to "summary: an idea about tasks",
            "Tasks/Write.md" to
                "status: Doing\npriority: 2\nproject: \"[[Home]]\"\nactive: true\ntags: [work]\ndue date: 2026-12-01",
            "Tasks/Review.md" to "status: Todo\npriority: 1\nproject: \"[[Home]]\"\nactive: false\ntags: [work/review]",
            "Tasks/Urgent.md" to "status: Todo\npriority: 4\nproject: \"[[Other]]\"\narea: [\"[[Home]]\", \"[[Other]]\"]\ntags: [urgent]",
        )
    private val files = pages.keys + listOf("image.png", "T.base")
    private val properties = pages.mapValues { (_, yaml) -> FrontmatterParser.parse("---\n$yaml\n---\n") }
    private val tasks = listOf("Tasks/Review.md", "Tasks/Urgent.md", "Tasks/Write.md")

    private fun evaluate(
        base: String,
        raw: String = "T.base",
        host: String = "Home.md",
    ): Dataview = BaseEvaluator(files, properties, mapOf("T.base" to BaseParser.parse(base))).evaluate(host, raw)

    private fun table(
        filter: String,
        rest: String = "",
    ) = "views:\n  - type: table\n    name: T\n    filters: ${Json.encodeToString(filter)}\n$rest"

    private fun rows(filter: String): List<String> {
        val view = evaluate(table(filter))
        assertNull(view.error)
        return view.rows.map { it.path }
    }

    private fun error(
        base: String,
        raw: String = "T.base",
    ): String {
        val view = evaluate(base, raw)
        assertEquals(emptyList(), view.rows)
        return assertNotNull(view.error)
    }

    // ------ Expression forms ------

    @Test
    fun equalsComparesText() = assertEquals(listOf("Tasks/Write.md"), rows("""status == "Doing""""))

    @Test
    fun notEqualsIncludesPagesWithoutTheProperty() =
        assertEquals(
            listOf("Home.md", "Notes/Idea.md", "Other.md", "T.base", "Tasks/Write.md", "image.png"),
            rows("""status != "Todo""""),
        )

    @Test
    fun lessThan() = assertEquals(listOf("Tasks/Review.md"), rows("priority < 2"))

    @Test
    fun lessOrEqual() = assertEquals(listOf("Tasks/Review.md", "Tasks/Write.md"), rows("priority <= 2"))

    @Test
    fun greaterThan() = assertEquals(listOf("Tasks/Urgent.md"), rows("priority > 2"))

    @Test
    fun greaterOrEqual() = assertEquals(listOf("Tasks/Urgent.md", "Tasks/Write.md"), rows("priority >= 2"))

    @Test
    fun andRequiresBoth() = assertEquals(listOf("Tasks/Urgent.md"), rows("""status == "Todo" && priority > 1"""))

    @Test
    fun orAcceptsEither() = assertEquals(listOf("Tasks/Urgent.md", "Tasks/Write.md"), rows("""status == "Doing" || priority > 3"""))

    @Test
    fun notInverts() =
        assertEquals(listOf("Home.md", "Notes/Idea.md", "Other.md", "T.base", "image.png"), rows("""!file.inFolder("Tasks")"""))

    @Test
    fun parenthesesGroup() =
        assertEquals(listOf("Tasks/Review.md", "Tasks/Write.md"), rows("""(status == "Doing" || status == "Todo") && priority < 4"""))

    @Test
    fun singleQuotedString() = assertEquals(listOf("Tasks/Write.md"), rows("status == 'Doing'"))

    @Test
    fun decimalNumber() = assertEquals(listOf("Tasks/Urgent.md", "Tasks/Write.md"), rows("priority > 1.5"))

    @Test
    fun booleanLiteral() {
        assertEquals(listOf("Tasks/Write.md"), rows("active == true"))
        assertEquals(listOf("Tasks/Review.md"), rows("active == false"))
    }

    @Test
    fun bareProperty() = assertEquals(listOf("Tasks/Write.md"), rows("active"))

    @Test
    fun notePrefixedProperty() = assertEquals(listOf("Tasks/Review.md", "Tasks/Urgent.md"), rows("""note.status == "Todo""""))

    @Test
    fun noteIndexedPropertyWithSpace() = assertEquals(listOf("Tasks/Write.md"), rows("""note["due date"] == "2026-12-01""""))

    @Test
    fun fileName() = assertEquals(listOf("Tasks/Write.md"), rows("""file.name == "Write.md""""))

    @Test
    fun fileFolder() {
        assertEquals(tasks, rows("""file.folder == "Tasks""""))
        assertEquals(listOf("Home.md", "Other.md", "T.base", "image.png"), rows("""file.folder == "/""""))
    }

    @Test
    fun fileTags() = assertEquals(listOf("Tasks/Write.md"), rows("""file.tags.contains("work")"""))

    @Test
    fun fileInFolderIncludesSubfoldersOnly() {
        assertEquals(tasks, rows("""file.inFolder("Tasks")"""))
        assertEquals(emptyList(), rows("""file.inFolder("Task")"""))
    }

    @Test
    fun fileHasTagMatchesAnyTagAndNestedTags() {
        assertEquals(listOf("Tasks/Review.md", "Tasks/Write.md"), rows("""file.hasTag("work")"""))
        assertEquals(listOf("Tasks/Urgent.md"), rows("""file.hasTag("#urgent", "none")"""))
    }

    @Test
    fun containsOnText() = assertEquals(listOf("Notes/Idea.md"), rows("""summary.contains("idea")"""))

    @Test
    fun linkPropertyEqualsThis() = assertEquals(listOf("Tasks/Review.md", "Tasks/Write.md"), rows("project == this"))

    @Test
    fun linkListContainsThis() = assertEquals(listOf("Tasks/Urgent.md"), rows("area.contains(this)"))

    @Test
    fun thisIsTheEmbeddingPage() =
        assertEquals(listOf("Tasks/Urgent.md"), evaluate(table("project == this"), host = "Other.md").rows.map { it.path })

    @Test
    fun thisProperty() {
        assertEquals(listOf("Tasks/Urgent.md"), rows("priority >= this.urgent"))
        assertEquals(listOf("Tasks/Write.md"), rows("""status == this["focus"]"""))
    }

    @Test
    fun thisFileField() = assertEquals(listOf("Home.md"), rows("file.name == this.file.name"))

    @Test
    fun fileEqualsThis() = assertEquals(listOf("Home.md"), rows("file == this"))

    // ------ Filter groups ------

    @Test
    fun yamlGroupsCombine() {
        val base =
            """
            filters:
              and:
                - file.inFolder("Tasks")
                - not:
                    - status == "Doing"
                    - priority > 3
            views:
              - type: table
                name: Open
              - type: table
                name: Either
                filters:
                  or:
                    - status == "Doing"
                    - priority > 3
            """.trimIndent()
        assertEquals(listOf("Tasks/Review.md"), evaluate(base, "T.base#Open").rows.map { it.path })
        assertEquals(emptyList(), evaluate(base, "T.base#Either").rows.map { it.path })
    }

    @Test
    fun viewFilterAndsWithBaseFilter() {
        val base = "filters: 'file.inFolder(\"Tasks\")'\n${table("priority > 1")}"
        assertEquals(listOf("Tasks/Urgent.md", "Tasks/Write.md"), evaluate(base).rows.map { it.path })
    }

    // ------ View shape ------

    @Test
    fun orderSetsColumnsAndValues() {
        val view =
            evaluate(
                table(
                    """file.name == "Write.md" || file.name == "Other.md"""",
                    "    order:\n      - file.name\n      - status\n      - note[\"due date\"]\n      - project\n      - file.tags\n",
                ),
            )
        val columns = listOf("file.name", "status", "note[\"due date\"]", "project", "file.tags")
        assertEquals(columns, view.columns)
        assertEquals(
            listOf(
                mapOf(
                    "file.name" to TextValue("Other.md"),
                    "status" to NullValue,
                    "note[\"due date\"]" to NullValue,
                    "project" to NullValue,
                    "file.tags" to ListValue(emptyList()),
                ),
                mapOf(
                    "file.name" to TextValue("Write.md"),
                    "status" to TextValue("Doing"),
                    "note[\"due date\"]" to DateValue("2026-12-01"),
                    "project" to LinkValue("Home"),
                    "file.tags" to ListValue(listOf(TextValue("work"))),
                ),
            ),
            view.rows.map { it.values },
        )
    }

    @Test
    fun sortOrdersRowsWithMissingValuesLast() {
        val sort = "    sort:\n      - property: priority\n        direction: DESC\n"
        assertEquals(listOf("Tasks/Urgent.md", "Tasks/Write.md", "Tasks/Review.md"), evaluateRows("file.inFolder(\"Tasks\")", sort))
        val ascending = "    sort:\n      - property: priority\n        direction: ASC\n"
        assertEquals(
            listOf("Tasks/Review.md", "Tasks/Write.md", "Tasks/Urgent.md", "Notes/Idea.md"),
            evaluateRows("file.inFolder(\"Tasks\") || file.inFolder(\"Notes\")", ascending),
        )
    }

    @Test
    fun limitKeepsTheFirstRows() {
        val rest = "    sort:\n      - property: priority\n        direction: DESC\n    limit: 2\n"
        assertEquals(listOf("Tasks/Urgent.md", "Tasks/Write.md"), evaluateRows("file.inFolder(\"Tasks\")", rest))
    }

    @Test
    fun groupBySortsByGroupFirst() {
        val rest =
            "    groupBy:\n      property: status\n      direction: DESC\n    sort:\n      - property: priority\n        direction: ASC\n"
        val view = evaluate(table("file.inFolder(\"Tasks\")", rest))
        assertEquals(listOf("Tasks/Review.md", "Tasks/Urgent.md", "Tasks/Write.md"), view.rows.map { it.path })
        assertEquals(listOf(TextValue("Todo"), TextValue("Todo"), TextValue("Doing")), view.rows.map { it.group })
        assertNull(evaluate(table("file.inFolder(\"Tasks\")")).rows.first().group)
    }

    @Test
    fun groupOrderShowsOnlyListedGroupsInThatOrder() {
        val rest = "    groupBy:\n      property: priority\n      direction: ASC\n    groupOrder:\n      - 4\n      - 1\n"
        assertEquals(listOf("Tasks/Urgent.md", "Tasks/Review.md"), evaluateRows("file.inFolder(\"Tasks\")", rest))
    }

    private fun evaluateRows(
        filter: String,
        rest: String,
    ) = evaluate(table(filter, rest)).rows.map { it.path }

    // ------ Embed resolution ------

    @Test
    fun idHashesHostAndEmbedText() {
        val expected = MessageDigest.getInstance("SHA-256").digest("Home.md\nT.base#T".toByteArray()).toHexString()
        assertEquals(expected, evaluate(table("true"), "T.base#T").id)
    }

    @Test
    fun embedWithoutViewNameUsesTheFirstView() {
        val view = evaluate("views:\n  - type: table\n    name: First\n  - type: table\n    name: Second\n")
        assertEquals("First", view.view)
        assertEquals("T.base", view.base)
    }

    @Test
    fun sameInputsGiveTheSameHash() = assertEquals(evaluate(table("true")).resultHash, evaluate(table("true")).resultHash)

    // ------ Errors never throw ------

    @Test
    fun missingBaseIsAnError() = assertTrue("Nope.base" in error(table("true"), "Nope.base#T"))

    @Test
    fun missingViewIsAnError() = assertTrue("Nope" in error(table("true"), "T.base#Nope"))

    @Test
    fun nonTableViewIsAnError() = assertTrue("cards" in error("views:\n  - type: cards\n    name: Cards\n"))

    @Test
    fun unsupportedOperatorIsAnError() = assertTrue("*" in error(table("priority * 2 > 3")))

    @Test
    fun nonAsciiDigitIsAnError() {
        error(table("priority > \u0661"))
    }

    @Test
    fun unsupportedColumnIsAnError() = assertTrue("formula" in error(table("true", "    order:\n      - formula.total\n")))

    @Test
    fun unsupportedViewLeavesOtherViewsWorking() {
        val base = "views:\n  - type: table\n    name: Good\n  - type: table\n    name: Bad\n    filters: 'a + b'\n"
        assertNull(evaluate(base, "T.base#Good").error)
        assertNotNull(evaluate(base, "T.base#Bad").error)
    }

    @Test
    fun invalidYamlIsAnError() {
        error("views: [\n")
        error("filters:\n  xor:\n    - a\nviews: []\n")
    }
}
