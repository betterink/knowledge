package ink.knowledge.repository.publication

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.enums.conversion.ReceiptState
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.conversion.StoredReceipt
import ink.knowledge.repository.conversion.ConversionRepository
import org.flywaydb.core.Flyway
import java.nio.file.Files
import java.sql.DriverManager
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith

class PublicationRepositoryTest {
    private val directory = Files.createTempDirectory("publications")
    private val ship = SelectedEdit("edit", "ship")
    private val attempt = StoredPublication("attempt", "job", "Tasks.md", "before", "after", listOf(ship))

    @Test
    fun aPreparedAttemptSurvivesRestartWithoutAReceipt() {
        journal { prepare(attempt) }
        assertEquals(listOf(attempt), journal { preparedPublications() })
        assertEquals(emptyList(), journal { receipts("job") })
    }

    @Test
    fun retriesKeepOneOpenAttemptPerNote() {
        journal { prepare(attempt) }
        repeat(20) { retry ->
            assertFailsWith<IllegalStateException> { journal { prepare(attempt.copy(publicationId = "retry-$retry")) } }
        }
        assertEquals(listOf(attempt), journal { preparedPublications() })
        journal { finish("attempt", PublicationState.ABANDONED) }
        journal { prepare(attempt.copy(publicationId = "next")) }
        assertEquals(listOf("next"), journal { preparedPublications() }.map { it.publicationId })
    }

    @Test
    fun anAttemptFinishesOnce() {
        journal { prepare(attempt) }
        journal { finish("attempt", PublicationState.PUBLISHED) }
        assertFailsWith<IllegalStateException> { journal { finish("attempt", PublicationState.ABANDONED) } }
        assertEquals(attempt.copy(state = PublicationState.PUBLISHED), journal { publication("attempt") })
    }

    @Test
    fun conflictingChoicesKeepTheFirstReceipt() {
        journal { prepare(attempt) }
        val winner = StoredReceipt(ship, ReceiptState.APPLIED, publicationId = "attempt")
        journal { recordReceipts("job", listOf(winner)) }
        journal { recordReceipts("job", listOf(StoredReceipt(ship.copy(proposalId = "test"), ReceiptState.SATISFIED))) }
        assertEquals(listOf(winner), journal { receipts("job") })
    }

    @Test
    fun upgradingKeepsCopiesOutOfVerifiedReceipts() {
        val legacy = Files.createTempDirectory("legacy")
        val url = "jdbc:sqlite:${legacy.resolve("knowledge.db")}"
        Flyway
            .configure()
            .dataSource(url, null, null)
            .target("5")
            .load()
            .migrate()
        DriverManager.getConnection(url).use { connection ->
            connection.createStatement().use {
                it.execute("INSERT INTO conversion_jobs (job_id, request_id, request, source) VALUES ('old', 'old', '{}', NULL)")
                it.execute("INSERT INTO applications VALUES ('edit', 'old', 'ship', 'applied')")
            }
        }
        val upgraded = PublicationRepository(openDatabase(legacy))
        assertEquals(emptyList(), upgraded.receipts("old") + upgraded.preparedPublications())
        DriverManager.getConnection(url).use { connection ->
            connection.createStatement().use {
                val row = it.executeQuery("SELECT edit_id, proposal_id, state FROM applications")
                assertEquals(listOf("edit", "ship", "applied"), (1..3).map(row::getString))
            }
        }
    }

    init {
        ConversionRepository(openDatabase(directory)).transaction {
            insert("job", ConversionRequest("request", "Tasks.md", "base", emptyList()), emptyList(), "before")
        }
    }

    private fun <T> journal(block: PublicationRepository.() -> T): T = PublicationRepository(openDatabase(directory)).block()
}
