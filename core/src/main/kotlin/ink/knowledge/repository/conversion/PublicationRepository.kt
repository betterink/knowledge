package ink.knowledge.repository.conversion

import ink.knowledge.enums.conversion.ConflictState
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.StoredConflict
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import org.jetbrains.exposed.v1.core.ResultRow
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.core.inList
import org.jetbrains.exposed.v1.jdbc.batchInsert
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.insertIgnore
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.update

/** Journals [publication] before its exchange; one attempt per note stays open. */
internal fun ConversionRepository.Tx.prepare(publication: StoredPublication) {
    check(preparedPublications().none { it.notePath == publication.notePath }) { "Publication pending: ${publication.notePath}" }
    Publications.insert {
        it[publicationId] = publication.publicationId
        it[jobId] = publication.jobId
        it[notePath] = publication.notePath
        it[expected] = publication.expected
        it[candidate] = publication.candidate
        it[state] = PublicationState.PREPARED.name.lowercase()
    }
    PublicationEdits.batchInsert(publication.edits, shouldReturnGeneratedValues = false) {
        this[PublicationEdits.publicationId] = publication.publicationId
        this[PublicationEdits.editId] = it.editId
        this[PublicationEdits.proposalId] = it.proposalId
    }
}

/** Attempts whose exchange has no recorded outcome. */
internal fun ConversionRepository.Tx.preparedPublications(): List<StoredPublication> =
    Publications
        .selectAll()
        .where { Publications.state eq PublicationState.PREPARED.name.lowercase() }
        .map(::publication)

internal fun ConversionRepository.Tx.publication(id: String): StoredPublication? =
    Publications
        .selectAll()
        .where { Publications.publicationId eq id }
        .singleOrNull()
        ?.let(::publication)

/** Records the outcome of a prepared attempt once. */
internal fun ConversionRepository.Tx.finish(
    publicationId: String,
    state: PublicationState,
) {
    val finished =
        Publications.update({
            (Publications.publicationId eq publicationId) and (Publications.state eq PublicationState.PREPARED.name.lowercase())
        }) { it[Publications.state] = state.name.lowercase() }
    check(finished == 1) { "Publication already finished: $publicationId" }
}

/** Keeps the first receipt of an edit. */
internal fun ConversionRepository.Tx.recordReceipts(
    jobId: String,
    receipts: List<StoredReceipt>,
) {
    EditReceipts.batchInsert(receipts, ignore = true, shouldReturnGeneratedValues = false) {
        this[EditReceipts.editId] = it.edit.editId
        this[EditReceipts.jobId] = jobId
        this[EditReceipts.proposalId] = it.edit.proposalId
        this[EditReceipts.state] = it.state.name.lowercase()
        this[EditReceipts.publicationId] = it.publicationId
        this[EditReceipts.conflictId] = it.conflictId
    }
}

internal fun ConversionRepository.Tx.receipts(jobId: String): List<StoredReceipt> =
    EditReceipts.selectAll().where { EditReceipts.jobId eq jobId }.map {
        StoredReceipt(
            SelectedEdit(it[EditReceipts.editId], it[EditReceipts.proposalId]),
            ReceiptState.valueOf(it[EditReceipts.state].uppercase()),
            it[EditReceipts.publicationId],
            it[EditReceipts.conflictId],
        )
    }

/** Keeps the first record of a conflict ID. */
internal fun ConversionRepository.Tx.openConflict(conflict: StoredConflict) {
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

internal fun ConversionRepository.Tx.conflict(id: String): StoredConflict? =
    Conflicts
        .selectAll()
        .where { Conflicts.conflictId eq id }
        .singleOrNull()
        ?.let(::conflict)

/** Open conflicts without a companion note. */
internal fun ConversionRepository.Tx.unexportedConflicts(): List<StoredConflict> =
    Conflicts
        .selectAll()
        .where { (Conflicts.exported eq false) and (Conflicts.state eq ConflictState.OPEN.name.lowercase()) }
        .map(::conflict)

internal fun ConversionRepository.Tx.markExported(conflictId: String) {
    Conflicts.update({ Conflicts.conflictId eq conflictId }) { it[exported] = true }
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

private fun publication(row: ResultRow) =
    StoredPublication(
        row[Publications.publicationId],
        row[Publications.jobId],
        row[Publications.notePath],
        row[Publications.expected],
        row[Publications.candidate],
        PublicationEdits
            .select(PublicationEdits.editId, PublicationEdits.proposalId)
            .where { PublicationEdits.publicationId eq row[Publications.publicationId] }
            .map { SelectedEdit(it[PublicationEdits.editId], it[PublicationEdits.proposalId]) },
        PublicationState.valueOf(row[Publications.state].uppercase()),
    )

internal object Publications : Table("publications") {
    val publicationId = text("publication_id")
    val jobId = text("job_id").references(ConversionJobs.jobId)
    val notePath = text("note_path")
    val expected = text("expected")
    val candidate = text("candidate")
    val state = text("state").check { it inList listOf("prepared", "published", "abandoned") }

    override val primaryKey = PrimaryKey(publicationId)
}

internal object PublicationEdits : Table("publication_edits") {
    val publicationId = text("publication_id").references(Publications.publicationId)
    val editId = text("edit_id")
    val proposalId = text("proposal_id")

    override val primaryKey = PrimaryKey(publicationId, editId)
}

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

internal object EditReceipts : Table("edit_receipts") {
    val editId = text("edit_id")
    val jobId = text("job_id").references(ConversionJobs.jobId)
    val proposalId = text("proposal_id")
    val state = text("state").check { it inList listOf("applied", "satisfied", "conflict", "dismissed") }
    val publicationId = text("publication_id").references(Publications.publicationId).nullable()
    val conflictId = text("conflict_id").references(Conflicts.conflictId).nullable()

    override val primaryKey = PrimaryKey(editId)

    init {
        index("edit_receipts_job", false, jobId)
    }
}
