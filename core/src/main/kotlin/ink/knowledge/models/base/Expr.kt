package ink.knowledge.models.base

/** A parsed Base filter, column or sort expression. */
sealed interface Expr {
    data class Literal(
        val value: Value,
    ) : Expr

    /** `file` for the row, `this` for the embedding page. */
    data class FileOf(
        val subject: Subject,
    ) : Expr

    data class NoteProperty(
        val subject: Subject,
        val name: String,
    ) : Expr

    data class FileProperty(
        val subject: Subject,
        val field: FileField,
    ) : Expr

    data class InFolder(
        val subject: Subject,
        val folder: Expr,
    ) : Expr

    data class HasTag(
        val subject: Subject,
        val tags: List<Expr>,
    ) : Expr

    data class Contains(
        val receiver: Expr,
        val value: Expr,
    ) : Expr

    data class Not(
        val operand: Expr,
    ) : Expr

    data class Binary(
        val operator: Operator,
        val left: Expr,
        val right: Expr,
    ) : Expr
}

/** Whose file an expression reads: the row being filtered, or the embedding page. */
enum class Subject { ROW, THIS }

enum class FileField(
    val key: String,
) {
    NAME("name"),
    FOLDER("folder"),
    TAGS("tags"),
}

enum class Operator(
    val symbol: String,
) {
    EQ("=="),
    NE("!="),
    LE("<="),
    GE(">="),
    LT("<"),
    GT(">"),
    AND("&&"),
    OR("||"),
}
