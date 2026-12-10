package ink.knowledge.util.page

import ink.knowledge.models.page.BoolValue
import ink.knowledge.models.page.DateValue
import ink.knowledge.models.page.LinkValue
import ink.knowledge.models.page.ListValue
import ink.knowledge.models.page.NullValue
import ink.knowledge.models.page.NumberValue
import ink.knowledge.models.page.TextValue
import kotlin.test.Test
import kotlin.test.assertEquals

class FrontmatterParserTest {
    @Test
    fun readsEveryValueKind() {
        val text =
            """
            ---
            status: Doing
            priority: 2
            ratio: 0.5
            active: true
            Created: 2026-11-20
            seen: "2026-11-20 09:30"
            parent: "[[Projects/Home|Home]]"
            area:
              - "[[Work]]"
              - Personal
            due:
            ---
            # Body
            status: ignored
            """.trimIndent()
        assertEquals(
            mapOf(
                "status" to TextValue("Doing"),
                "priority" to NumberValue(2.0),
                "ratio" to NumberValue(0.5),
                "active" to BoolValue(true),
                "Created" to DateValue("2026-11-20"),
                "seen" to DateValue("2026-11-20T09:30"),
                "parent" to LinkValue("Projects/Home|Home"),
                "area" to ListValue(listOf(LinkValue("Work"), TextValue("Personal"))),
                "due" to NullValue,
            ),
            FrontmatterParser.parse(text),
        )
    }

    @Test
    fun pageWithoutFrontmatterHasNoProperties() {
        assertEquals(emptyMap(), FrontmatterParser.parse("# Title\n---\nstatus: x\n---\n"))
        assertEquals(emptyMap(), FrontmatterParser.parse("---\nstatus: never closed\n"))
    }

    @Test
    fun invalidYamlHasNoProperties() {
        assertEquals(emptyMap(), FrontmatterParser.parse("---\nCreated: {{date:YYYY-MM-DD}}\n  bad: [\n---\n"))
        assertEquals(emptyMap(), FrontmatterParser.parse("---\na: 1\na: 2\n---\n"))
        assertEquals(emptyMap(), FrontmatterParser.parse("---\n---\n"))
        assertEquals(emptyMap(), FrontmatterParser.parse("---\n- a list\n---\n"))
    }

    @Test
    fun windowsLineEndingsAreRead() {
        assertEquals(mapOf("status" to TextValue("Done")), FrontmatterParser.parse("---\r\nstatus: Done\r\n---\r\nbody"))
    }

    @Test
    fun bodyStartsAfterClosingFence() {
        val text = "---\r\nstatus: Done\r\n---\r\n# Body"
        assertEquals(text.indexOf("# Body"), FrontmatterParser.bodyStart(text))
        assertEquals(7, FrontmatterParser.bodyStart("---\n---"))
        assertEquals(0, FrontmatterParser.bodyStart("---\nstatus: never closed\n"))
        assertEquals(0, FrontmatterParser.bodyStart("# Title\n---\nstatus: x\n---\n"))
    }

    @Test
    fun outOfRangeNumberIsText() {
        assertEquals(
            mapOf("amount" to TextValue("1e309"), "ratio" to NumberValue(1.5)),
            FrontmatterParser.parse("---\namount: 1e309\nratio: 1.5\n---\n"),
        )
    }
}
