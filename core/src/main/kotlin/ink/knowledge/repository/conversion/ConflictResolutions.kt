package ink.knowledge.repository.conversion

import ink.knowledge.enums.conversion.ConflictState
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConflictResolution
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredResolution
import org.jetbrains.exposed.v1.core.Op
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.jdbc.deleteWhere
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.update

/** Records a decision; one with a publication counts once its exchange is proven. */
internal fun ConversionRepository.Tx.recordResolution(resolution: StoredResolution) {
    ConflictResolutions.insert {
        it[requestId] = resolution.resolution.requestId
        it[conflictId] = resolution.conflictId
        it[ConflictResolutions.resolution] = ApiJson.encodeToString(resolution.resolution)
        it[publicationId] = resolution.publicationId
    }
}

internal fun ConversionRepository.Tx.resolutionByRequest(requestId: String): StoredResolution? =
    resolution { ConflictResolutions.requestId eq requestId }

internal fun ConversionRepository.Tx.resolutionByPublication(publicationId: String): StoredResolution? =
    resolution { ConflictResolutions.publicationId eq publicationId }

/** Forgets a decision whose exchange never happened, so its request can retry. */
internal fun ConversionRepository.Tx.discardResolution(publicationId: String) {
    ConflictResolutions.deleteWhere { ConflictResolutions.publicationId eq publicationId }
}

/** Closes a conflict and replaces the receipts it held. */
internal fun ConversionRepository.Tx.closeConflict(
    conflictId: String,
    jobId: String,
    receipts: List<StoredReceipt>,
) {
    Conflicts.update({ Conflicts.conflictId eq conflictId }) { it[state] = ConflictState.RESOLVED.name.lowercase() }
    EditReceipts.deleteWhere { EditReceipts.conflictId eq conflictId }
    recordReceipts(jobId, receipts)
}

internal fun ConversionRepository.Tx.openConflictIds(notePath: String): List<String> =
    Conflicts
        .select(Conflicts.conflictId)
        .where { (Conflicts.notePath eq notePath) and (Conflicts.state eq ConflictState.OPEN.name.lowercase()) }
        .orderBy(Conflicts.conflictId)
        .map { it[Conflicts.conflictId] }

private fun resolution(condition: () -> Op<Boolean>): StoredResolution? =
    ConflictResolutions.selectAll().where(condition).singleOrNull()?.let {
        StoredResolution(
            it[ConflictResolutions.conflictId],
            ApiJson.decodeFromString<ConflictResolution>(it[ConflictResolutions.resolution]),
            it[ConflictResolutions.publicationId],
        )
    }

internal object ConflictResolutions : Table("conflict_resolutions") {
    val requestId = text("request_id")
    val conflictId = text("conflict_id").references(Conflicts.conflictId)
    val resolution = text("resolution")
    val publicationId = text("publication_id").references(Publications.publicationId).nullable()

    override val primaryKey = PrimaryKey(requestId)
}
