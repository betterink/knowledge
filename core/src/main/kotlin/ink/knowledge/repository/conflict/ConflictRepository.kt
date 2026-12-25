package ink.knowledge.repository.conflict

import ink.knowledge.enums.conflict.ConflictState
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.repository.conversion.ConversionJobs
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.core.inList
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.insertIgnore
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.transactions.transaction

/** Disputed edits; calls join the caller's transaction on the same database. */
class ConflictRepository(
    private val database: Database,
) {
    /** Keeps the first record of a conflict ID. */
    fun open(conflict: StoredConflict) {
        transaction(database) {
            Conflicts.insertIgnore {
                it[conflictId] = conflict.conflictId
                it[jobId] = conflict.jobId
                it[notePath] = conflict.notePath
                it[base] = conflict.base
                it[proposed] = conflict.proposed
                it[observed] = conflict.observed
                it[state] = conflict.state.name.lowercase()
            }
        }
    }

    fun find(id: String): StoredConflict? =
        transaction(database) {
            Conflicts.selectAll().where { Conflicts.conflictId eq id }.singleOrNull()?.let {
                StoredConflict(
                    it[Conflicts.conflictId],
                    it[Conflicts.jobId],
                    it[Conflicts.notePath],
                    it[Conflicts.base],
                    it[Conflicts.proposed],
                    it[Conflicts.observed],
                    ConflictState.valueOf(it[Conflicts.state].uppercase()),
                )
            }
        }
}

internal object Conflicts : Table("conflicts") {
    val conflictId = text("conflict_id")
    val jobId = text("job_id").references(ConversionJobs.jobId)
    val notePath = text("note_path")
    val base = text("base")
    val proposed = text("proposed")
    val observed = text("observed")
    val state = text("state").check { it inList listOf("open", "resolved") }

    override val primaryKey = PrimaryKey(conflictId)

    init {
        index("conflicts_note", false, notePath, state)
    }
}
