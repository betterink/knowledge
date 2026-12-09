package ink.knowledge.lint

import com.pinterest.ktlint.rule.engine.api.Code
import com.pinterest.ktlint.rule.engine.api.KtLintRuleEngine
import kotlin.test.Test
import kotlin.test.assertEquals

class KnowledgeRuleSetTest {
    private val engine = KtLintRuleEngine(KnowledgeRuleSetProvider().getRuleProviders())

    private fun violations(snippet: String): List<String> =
        buildList { engine.lint(Code.fromSnippet(snippet)) { add(it.ruleId.value) } }

    @Test
    fun `flags for loops`() {
        assertEquals(listOf("knowledge:no-for-loop"), violations("fun f(xs: List<Int>) { for (x in xs) println(x) }"))
    }

    @Test
    fun `allows while loops and forEach`() {
        assertEquals(emptyList(), violations("fun f(xs: List<Int>) { while (xs.isEmpty()) {}; xs.forEach { println(it) } }"))
    }

    @Test
    fun `flags local var in functions and lambdas`() {
        val snippet = "fun f() { var a = 0; listOf(1).forEach { var b = it } }"
        assertEquals(listOf("knowledge:no-local-var", "knowledge:no-local-var"), violations(snippet))
    }

    @Test
    fun `allows var properties and local val`() {
        assertEquals(emptyList(), violations("var top = 0\nclass C { var state = 0; fun f() { val a = 0 } }"))
    }
}
