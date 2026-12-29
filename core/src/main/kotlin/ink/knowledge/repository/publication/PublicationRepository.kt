package ink.knowledge.repository.publication

import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ApplyRequest
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.models.conversion.StoredRequest
import ink.knowledge.repository.conflict.Conflicts
import ink.knowledge.repository.conversion.ConversionJobs
import org.jetbrains.exposed.v1.core.ResultRow
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.core.inList
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.batchInsert
import org.jetbrains.exposed.v1.jdbc.deleteWhere
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.insertIgnore
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.update
import org.jetbrains.exposed.v1.jdbc.transactions.transaction as exposedTransaction

/** The journal of note exchanges and the receipts they prove. */
class PublicationRepository(
    private val database: Database,
) {
    /** Runs [block] atomically; repositories of the same database join in. */
    fun <T> transaction(block: () -> T): T = exposedTransaction(database) { block() }

    /** Journals [publication] before its exchange; one attempt per note stays open. */
    fun prepare(publication: StoredPublication) =
        transaction {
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
    fun preparedPublications(): List<StoredPublication> =
        transaction {
            Publications
                .selectAll()
                .where { Publications.state eq PublicationState.PREPARED.name.lowercase() }
                .map(::publication)
        }

    fun publication(id: String): StoredPublication? =
        transaction {
            Publications
                .selectAll()
                .where { Publications.publicationId eq id }
                .singleOrNull()
                ?.let(::publication)
        }

    /** Records the outcome of a prepared attempt once. */
    fun finish(
        publicationId: String,
        state: PublicationState,
    ) = transaction {
        val finished =
            Publications.update({
                (Publications.publicationId eq publicationId) and (Publications.state eq PublicationState.PREPARED.name.lowercase())
            }) { it[Publications.state] = state.name.lowercase() }
        check(finished == 1) { "Publication already finished: $publicationId" }
    }

    /** Keeps the first receipt of an edit. */
    fun recordReceipts(
        jobId: String,
        receipts: List<StoredReceipt>,
    ) {
        transaction {
            EditReceipts.batchInsert(receipts, ignore = true, shouldReturnGeneratedValues = false) {
                this[EditReceipts.editId] = it.edit.editId
                this[EditReceipts.jobId] = jobId
                this[EditReceipts.proposalId] = it.edit.proposalId
                this[EditReceipts.state] = it.state.name.lowercase()
                this[EditReceipts.publicationId] = it.publicationId
                this[EditReceipts.conflictId] = it.conflictId
            }
        }
    }

    /** Replaces the receipts [conflictId] held with its outcome. */
    fun settleReceipts(
        conflictId: String,
        jobId: String,
        receipts: List<StoredReceipt>,
    ) = transaction {
        EditReceipts.deleteWhere { EditReceipts.conflictId eq conflictId }
        recordReceipts(jobId, receipts)
    }

    fun receipts(jobId: String): List<StoredReceipt> =
        transaction {
            EditReceipts.selectAll().where { EditReceipts.jobId eq jobId }.map {
                StoredReceipt(
                    SelectedEdit(it[EditReceipts.editId], it[EditReceipts.proposalId]),
                    ReceiptState.valueOf(it[EditReceipts.state].uppercase()),
                    it[EditReceipts.publicationId],
                    it[EditReceipts.conflictId],
                )
            }
        }

    /** Keeps the first request under its ID and returns it. */
    fun admit(request: ApplyRequest): StoredRequest =
        transaction {
            ApplicationRequests.insertIgnore {
                it[requestId] = request.requestId
                it[ApplicationRequests.request] = ApiJson.encodeToString(request)
            }
            ApplicationRequests.selectAll().where { ApplicationRequests.requestId eq request.requestId }.single().let {
                StoredRequest(
                    ApiJson.decodeFromString(it[ApplicationRequests.request]),
                    it[ApplicationRequests.receipt]?.let<String, ApplicationReceipt>(ApiJson::decodeFromString),
                )
            }
        }

    /** Records the answer every repeat of the request gets. */
    fun answer(receipt: ApplicationReceipt) =
        transaction {
            ApplicationRequests.update({ ApplicationRequests.requestId eq receipt.applicationId }) {
                it[ApplicationRequests.receipt] = ApiJson.encodeToString(receipt)
            }
        }
}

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

internal object ApplicationRequests : Table("application_requests") {
    val requestId = text("request_id")
    val request = text("request")
    val receipt = text("receipt").nullable()

    override val primaryKey = PrimaryKey(requestId)
}
