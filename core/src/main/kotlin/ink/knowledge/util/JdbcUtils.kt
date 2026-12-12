package ink.knowledge.util

import java.sql.Connection
import java.sql.PreparedStatement

internal fun <T> Connection.execute(
    sql: String,
    vararg parameters: Any?,
    block: PreparedStatement.() -> T,
): T =
    prepareStatement(sql).use { statement ->
        parameters.forEachIndexed { index, value -> statement.setObject(index + 1, value) }
        statement.block()
    }
