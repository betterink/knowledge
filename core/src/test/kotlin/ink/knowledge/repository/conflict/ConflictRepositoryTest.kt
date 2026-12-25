package ink.knowledge.repository.conflict

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNull

class ConflictRepositoryTest {
    private val database = openDatabase(Files.createTempDirectory("conflicts"))
    private val conflicts = ConflictRepository(database)

    @Test
    fun aRetriedConflictKeepsItsFirstVersions() {
        val conflict = StoredConflict("conflict", "job", "Tasks.md", "base", "mine", "theirs")
        conflicts.open(conflict)
        conflicts.open(conflict.copy(observed = "later"))
        assertEquals(conflict, conflicts.find("conflict"))
        assertNull(conflicts.find("missing"))
    }

    @Test
    fun aFailedOutcomeRecordsNeitherReceiptsNorConflicts() {
        val publications = PublicationRepository(database)
        assertFailsWith<IllegalStateException> {
            publications.transaction {
                publications.recordReceipts("job", listOf(StoredReceipt(SelectedEdit("edit", "ship"), ReceiptState.SATISFIED)))
                conflicts.open(StoredConflict("conflict", "job", "Tasks.md", "base", "mine", "theirs"))
                error("interrupted")
            }
        }
        assertEquals(emptyList(), publications.receipts("job"))
        assertNull(conflicts.find("conflict"))
    }

    init {
        ConversionRepository(database).transaction {
            insert("job", ConversionRequest("request", "Tasks.md", "base", emptyList()), emptyList(), "before")
        }
    }
}
