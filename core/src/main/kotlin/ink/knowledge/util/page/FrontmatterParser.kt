package ink.knowledge.util.page

import com.charleskorn.kaml.Yaml
import com.charleskorn.kaml.YamlList
import com.charleskorn.kaml.YamlMap
import com.charleskorn.kaml.YamlNode
import com.charleskorn.kaml.YamlNull
import com.charleskorn.kaml.YamlScalar
import com.charleskorn.kaml.YamlTaggedNode
import ink.knowledge.models.page.BoolValue
import ink.knowledge.models.page.DateValue
import ink.knowledge.models.page.LinkValue
import ink.knowledge.models.page.ListValue
import ink.knowledge.models.page.NullValue
import ink.knowledge.models.page.NumberValue
import ink.knowledge.models.page.PropertyValue
import ink.knowledge.models.page.TextValue
import kotlinx.serialization.SerializationException

/** Typed frontmatter properties; invalid YAML yields none. */
object FrontmatterParser {
    private val number = Regex("""[-+]?(\d+(\.\d*)?|\.\d+)([eE][-+]?\d+)?""")
    private val date = Regex("""\d{4}-\d{2}-\d{2}([T ]\d{2}:\d{2}(:\d{2}(\.\d+)?)?)?""")
    private val link = Regex("""\[\[([^\[\]]+)]]""")

    fun parse(text: String): Map<String, PropertyValue> {
        val yaml = block(text) ?: return emptyMap()
        val root =
            try {
                Yaml.default.parseToYamlNode(yaml)
            } catch (_: SerializationException) {
                return emptyMap()
            }
        if (root !is YamlMap) return emptyMap()
        return root.entries.entries.associate { (key, node) -> key.content to value(node) }
    }

    /** Offset just past the closing `---` line, or 0 without frontmatter. */
    fun bodyStart(text: String): Int {
        val starts = generateSequence(0) { text.indexOf('\n', it).takeIf { end -> end >= 0 }?.plus(1) } + text.length
        val lines = starts.zipWithNext { start, end -> text.substring(start, end).trimEnd('\n').trimEnd('\r') to end }
        if (lines.firstOrNull()?.first != "---") return 0
        return lines.drop(1).firstOrNull { it.first == "---" }?.second ?: 0
    }

    /** The YAML between a leading `---` line and the next `---` line. */
    private fun block(text: String): String? {
        if (!text.startsWith("---")) return null
        val lines = text.lineSequence().map { it.trimEnd('\r') }.toList()
        if (lines.first() != "---") return null
        return lines
            .drop(1)
            .let { body -> body.indexOf("---").takeIf { it >= 0 }?.let(body::take) }
            ?.joinToString("") { "$it\n" }
    }

    private fun value(node: YamlNode): PropertyValue =
        when (node) {
            is YamlScalar -> scalar(node.content)
            is YamlList -> ListValue(node.items.map(::value))
            is YamlTaggedNode -> value(node.innerNode)
            is YamlNull, is YamlMap -> NullValue
        }

    private fun scalar(content: String): PropertyValue =
        when {
            content == "true" || content == "false" -> BoolValue(content.toBoolean())
            number.matches(content) -> content.toDouble().takeIf { it.isFinite() }?.let(::NumberValue) ?: TextValue(content)
            date.matches(content) -> DateValue(content.replace(' ', 'T'))
            else -> link.matchEntire(content)?.let { LinkValue(it.groupValues[1]) } ?: TextValue(content)
        }
}
