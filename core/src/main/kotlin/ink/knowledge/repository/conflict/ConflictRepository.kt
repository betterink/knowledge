package ink.knowledge.repository.conflict

import ink.knowledge.enums.conflict.ConflictState
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conflict.StoredResolution
import ink.knowledge.repository.conversion.ConversionJobs
import ink.knowledge.repository.publication.Publications
import org.jetbrains.exposed.v1.core.Op
import org.jetbrains.exposed.v1.core.ResultRow
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.core.inList
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.deleteWhere
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.insertIgnore
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.transactions.transaction
import org.jetbrains.exposed.v1.jdbc.update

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
            Conflicts
                .selectAll()
                .where { Conflicts.conflictId eq id }
                .singleOrNull()
                ?.let(::conflict)
        }

    /** Open conflicts without a companion note. */
    fun unexported(): List<StoredConflict> =
        transaction(database) {
            Conflicts
                .selectAll()
                .where { (Conflicts.exported eq false) and (Conflicts.state eq ConflictState.OPEN.name.lowercase()) }
                .map(::conflict)
        }

    fun markExported(conflictId: String) {
        transaction(database) { Conflicts.update({ Conflicts.conflictId eq conflictId }) { it[exported] = true } }
    }

    fun openIds(notePath: String): List<String> =
        transaction(database) {
            Conflicts
                .select(Conflicts.conflictId)
                .where { (Conflicts.notePath eq notePath) and (Conflicts.state eq ConflictState.OPEN.name.lowercase()) }
                .orderBy(Conflicts.conflictId)
                .map { it[Conflicts.conflictId] }
        }

    fun close(conflictId: String) {
        transaction(database) {
            Conflicts.update({ Conflicts.conflictId eq conflictId }) { it[state] = ConflictState.RESOLVED.name.lowercase() }
        }
    }

    /** Records a decision; one with a publication counts once its exchange is proven. */
    fun recordResolution(resolution: StoredResolution) {
        transaction(database) {
            ConflictResolutions.insert {
                it[requestId] = resolution.resolution.requestId
                it[conflictId] = resolution.conflictId
                it[ConflictResolutions.resolution] = ApiJson.encodeToString(resolution.resolution)
                it[publicationId] = resolution.publicationId
            }
        }
    }

    fun resolutionByRequest(requestId: String): StoredResolution? = resolution { ConflictResolutions.requestId eq requestId }

    fun resolutionByPublication(publicationId: String): StoredResolution? =
        resolution { ConflictResolutions.publicationId eq publicationId }

    /** Forgets a decision whose exchange never happened, so its request can retry. */
    fun discardResolution(publicationId: String) {
        transaction(database) { ConflictResolutions.deleteWhere { ConflictResolutions.publicationId eq publicationId } }
    }

    private fun resolution(condition: () -> Op<Boolean>): StoredResolution? =
        transaction(database) {
            ConflictResolutions.selectAll().where(condition).singleOrNull()?.let {
                StoredResolution(
                    it[ConflictResolutions.conflictId],
                    ApiJson.decodeFromString<ConflictResolution>(it[ConflictResolutions.resolution]),
                    it[ConflictResolutions.publicationId],
                )
            }
        }
}

private fun conflict(row: ResultRow) =
    StoredConflict(
        row[Conflicts.conflictId],
        row[Conflicts.jobId],
        row[Conflicts.notePath],
        row[Conflicts.base],
        row[Conflicts.proposed],
        row[Conflicts.observed],
        ConflictState.valueOf(row[Conflicts.state].uppercase()),
    )

internal object Conflicts : Table("conflicts") {
    val conflictId = text("conflict_id")
    val jobId = text("job_id").references(ConversionJobs.jobId)
    val notePath = text("note_path")
    val base = text("base")
    val proposed = text("proposed")
    val observed = text("observed")
    val state = text("state").check { it inList listOf("open", "resolved") }
    val exported = bool("exported").default(false)

    override val primaryKey = PrimaryKey(conflictId)

    init {
        index("conflicts_note", false, notePath, state)
    }
}

internal object ConflictResolutions : Table("conflict_resolutions") {
    val requestId = text("request_id")
    val conflictId = text("conflict_id").references(Conflicts.conflictId)
    val resolution = text("resolution")
    val publicationId = text("publication_id").references(Publications.publicationId).nullable()

    override val primaryKey = PrimaryKey(requestId)
}
