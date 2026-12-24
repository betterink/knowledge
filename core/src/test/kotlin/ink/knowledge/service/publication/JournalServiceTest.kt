package ink.knowledge.service.publication

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFalse

class JournalServiceTest {
    private val note = VaultFactory.create().resolve("Tasks.md").also { Files.writeString(it, "desktop\n") }
    private val vault = VaultFactory.properties(note.parent).let { it.copy(excluded = it.excluded + ".write-recovery") }
    private val files = FileService(vault)
    private val database = openDatabase(Files.createTempDirectory("journal"))
    private val conversions = ConversionRepository(database)
    private val publications = PublicationRepository(database)
    private val exchange = PublicationService(files, vault, ConversionProperties(System.getProperty("publicationHelper")))
    private val journal = JournalService(files, conversions, publications, ConflictRepository(database), exchange)
    private val attempt = StoredPublication("8f14e45f-ceea-467f-a8f5-0f4b1c0d3a11", "job", "Tasks.md", "before\n", "after\n", emptyList())

    @Test
    fun aNoteChangedBeforeTheExchangeIsLeftAlone() {
        publications.prepare(attempt)
        assertFalse(journal.publish(attempt))
        assertEquals("desktop\n", Files.readString(note))
        assertEquals(PublicationState.ABANDONED, publications.publication(attempt.publicationId)?.state)
    }

    @Test
    fun interruptedAttemptsSettleBeforeTheNextWriter() {
        publications.prepare(attempt)
        assertEquals(emptyList(), journal.settled("Tasks.md") { publications.preparedPublications() })
    }

    init {
        conversions.transaction {
            insert("job", ConversionRequest("request", "Tasks.md", "base", emptyList()), emptyList(), "before\n")
        }
    }
}
