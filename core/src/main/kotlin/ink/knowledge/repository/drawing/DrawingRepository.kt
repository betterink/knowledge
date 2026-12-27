package ink.knowledge.repository.drawing

import ink.knowledge.models.drawing.StoredExchange
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.deleteWhere
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.transactions.transaction

/** The exchange each drawing still has to settle. */
class DrawingRepository(
    private val database: Database,
) {
    fun unsettled(path: String): StoredExchange? =
        transaction(database) {
            DrawingExchanges.selectAll().where { DrawingExchanges.path eq path }.singleOrNull()?.let {
                StoredExchange(
                    it[DrawingExchanges.path],
                    it[DrawingExchanges.attemptId],
                    it[DrawingExchanges.baseHash],
                    it[DrawingExchanges.candidateHash],
                )
            }
        }

    /** Replaces the drawing's previous exchange, if any. */
    fun open(exchange: StoredExchange) {
        transaction(database) {
            close(exchange.path)
            DrawingExchanges.insert {
                it[path] = exchange.path
                it[attemptId] = exchange.attemptId
                it[baseHash] = exchange.baseHash
                it[candidateHash] = exchange.candidateHash
            }
        }
    }

    fun close(path: String) {
        transaction(database) { DrawingExchanges.deleteWhere { DrawingExchanges.path eq path } }
    }
}

internal object DrawingExchanges : Table("drawing_exchanges") {
    val path = text("path")
    val attemptId = text("attempt_id")
    val baseHash = text("base_hash")
    val candidateHash = text("candidate_hash")

    override val primaryKey = PrimaryKey(path)
}
