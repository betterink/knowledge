package ink.knowledge.service.base

import ink.knowledge.models.base.Expr
import ink.knowledge.models.base.FileField
import ink.knowledge.models.base.Operator
import ink.knowledge.models.base.Subject
import ink.knowledge.models.base.Value

/** Thrown for `.base` syntax outside the supported subset. */
class BaseSyntaxException(
    message: String,
) : RuntimeException(message)

/** Recursive-descent parser for the supported Base expression subset. */
object FilterExpression {
    private val comparisons = listOf(Operator.EQ, Operator.NE, Operator.LE, Operator.GE, Operator.LT, Operator.GT)

    fun parse(text: String): Expr = Parser(text).parse()

    private class Parser(
        private val text: String,
    ) {
        private var pos = 0

        fun parse(): Expr {
            val expr = or()
            skipSpace()
            if (pos < text.length) fail("unexpected '${text[pos]}'")
            return expr
        }

        private fun or(): Expr {
            var left = and()
            while (accept(Operator.OR.symbol)) left = Expr.Binary(Operator.OR, left, and())
            return left
        }

        private fun and(): Expr {
            var left = comparison()
            while (accept(Operator.AND.symbol)) left = Expr.Binary(Operator.AND, left, comparison())
            return left
        }

        private fun comparison(): Expr {
            val left = unary()
            val operator = comparisons.firstOrNull { accept(it.symbol) } ?: return left
            return Expr.Binary(operator, left, unary())
        }

        private fun unary(): Expr = if (accept("!")) Expr.Not(unary()) else postfix()

        private fun postfix(): Expr {
            var expr = primary()
            while (accept(".")) expr = member(expr, identifier())
            return expr
        }

        private fun primary(): Expr {
            skipSpace()
            val c = text.getOrNull(pos) ?: fail("unexpected end")
            return when {
                c == '(' -> {
                    pos++
                    or().also { expect(")") }
                }

                c == '"' || c == '\'' -> {
                    Expr.Literal(Value.Text(string()))
                }

                c.isDigit() -> {
                    Expr.Literal(Value.Number(number()))
                }

                c.isLetter() || c == '_' -> {
                    name(identifier())
                }

                else -> {
                    fail("unexpected '$c'")
                }
            }
        }

        private fun name(name: String): Expr =
            when (name) {
                "true" -> Expr.Literal(Value.Bool(true))
                "false" -> Expr.Literal(Value.Bool(false))
                "file" -> Expr.FileOf(Subject.ROW)
                "note" -> note(Subject.ROW)
                "this" -> self()
                else -> Expr.NoteProperty(Subject.ROW, name)
            }

        /** `this` alone is the embedding page; `this.x` and `this["x"]` read its properties. */
        private fun self(): Expr {
            if (peek('[')) return Expr.NoteProperty(Subject.THIS, key())
            if (!accept(".")) return Expr.FileOf(Subject.THIS)
            return when (val name = identifier()) {
                "file" -> Expr.FileOf(Subject.THIS)
                "note" -> note(Subject.THIS)
                else -> Expr.NoteProperty(Subject.THIS, name)
            }
        }

        private fun note(subject: Subject): Expr = Expr.NoteProperty(subject, if (accept(".")) identifier() else key())

        private fun member(
            receiver: Expr,
            name: String,
        ): Expr {
            if (peek('(')) return call(receiver, name, arguments())
            if (receiver !is Expr.FileOf) fail("unsupported property access .$name")
            val field = FileField.entries.firstOrNull { it.key == name } ?: fail("unsupported file property file.$name")
            return Expr.FileProperty(receiver.subject, field)
        }

        private fun call(
            receiver: Expr,
            name: String,
            arguments: List<Expr>,
        ): Expr =
            when (name) {
                "contains" -> Expr.Contains(receiver, arguments.singleOrNull() ?: fail("contains() takes one argument"))
                "inFolder" -> Expr.InFolder(file(receiver, name), arguments.singleOrNull() ?: fail("inFolder() takes one argument"))
                "hasTag" -> Expr.HasTag(file(receiver, name), arguments.ifEmpty { fail("hasTag() takes at least one tag") })
                else -> fail("unsupported function $name()")
            }

        private fun file(
            receiver: Expr,
            function: String,
        ): Subject = (receiver as? Expr.FileOf)?.subject ?: fail("$function() is only supported on file")

        private fun arguments(): List<Expr> {
            expect("(")
            if (accept(")")) return emptyList()
            val arguments = mutableListOf(or())
            while (accept(",")) arguments += or()
            expect(")")
            return arguments
        }

        private fun key(): String {
            expect("[")
            skipSpace()
            if (text.getOrNull(pos) != '"' && text.getOrNull(pos) != '\'') fail("expected a quoted property name")
            return string().also { expect("]") }
        }

        private fun identifier(): String {
            skipSpace()
            val start = pos
            while (pos < text.length && (text[pos].isLetterOrDigit() || text[pos] == '_')) pos++
            if (pos == start) fail("expected a name")
            return text.substring(start, pos)
        }

        private fun string(): String {
            val quote = text[pos++]
            val value = StringBuilder()
            while (pos < text.length && text[pos] != quote) {
                if (text[pos] == '\\') pos++
                value.append(text.getOrNull(pos++) ?: fail("unterminated string"))
            }
            if (pos >= text.length) fail("unterminated string")
            pos++
            return value.toString()
        }

        private fun number(): Double {
            val start = pos
            while (pos < text.length && text[pos].isDigit()) pos++
            if (text.getOrNull(pos) == '.' && text.getOrNull(pos + 1)?.isDigit() == true) {
                pos++
                while (pos < text.length && text[pos].isDigit()) pos++
            }
            return text.substring(start, pos).toDouble()
        }

        private fun peek(c: Char): Boolean {
            skipSpace()
            return text.getOrNull(pos) == c
        }

        private fun accept(token: String): Boolean {
            skipSpace()
            if (!text.startsWith(token, pos)) return false
            pos += token.length
            return true
        }

        private fun expect(token: String) {
            if (!accept(token)) fail("expected '$token'")
        }

        private fun skipSpace() {
            while (pos < text.length && text[pos].isWhitespace()) pos++
        }

        private fun fail(reason: String): Nothing = throw BaseSyntaxException("Unsupported expression `$text` at ${pos + 1}: $reason")
    }
}
