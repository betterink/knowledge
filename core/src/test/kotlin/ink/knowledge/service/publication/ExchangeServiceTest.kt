package ink.knowledge.service.publication

import ink.knowledge.models.drawing.StoredExchange
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.util.factory.ApplicationFixture
import ink.knowledge.util.hash.sha256
import java.nio.file.Files
import java.util.UUID
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNull

class ExchangeServiceTest : ApplicationFixture() {
    private val path = "Tasks.md"
    private val open = DrawingRepository(database)
    private val exchanges = ExchangeService(files, open, publisher)

    init {
        Files.writeString(note, "desktop")
    }

    @Test
    fun replacesOnlyWhatItExpects() {
        exchanges.exchange(path, "other".encodeToByteArray(), "tablet".encodeToByteArray()) { true }
        assertEquals("desktop", Files.readString(note))
        exchanges.exchange(path, "desktop".encodeToByteArray(), "tablet".encodeToByteArray()) { true }
        assertEquals("tablet", Files.readString(note))
        assertNull(open.unsettled(path))
    }

    @Test
    fun createsOnlyWhatIsMissing() {
        listOf("tablet", "other").forEach { exchanges.create("New.md", it.encodeToByteArray()) }
        assertEquals("tablet", Files.readString(root.resolve("New.md")))
    }

    @Test
    fun anInterruptedExchangeGivesTheExternalWriteBack() {
        val attempt = UUID.randomUUID().toString()
        publisher.publish(path, attempt, "desktop".encodeToByteArray(), "tablet".encodeToByteArray())
        open.open(StoredExchange(path, attempt, sha256("before".encodeToByteArray()), sha256("tablet".encodeToByteArray())))
        exchanges.settle(path)
        assertEquals("desktop", Files.readString(note))
        assertNull(open.unsettled(path))
    }

    @Test
    fun asksForAnotherSave() {
        assertEquals("File could not be saved, send it again: Tasks.md", exchanges.unsaved(path).message)
    }
}
