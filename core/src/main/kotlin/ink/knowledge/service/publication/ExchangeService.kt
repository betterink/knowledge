package ink.knowledge.service.publication

import ink.knowledge.enums.vault.PublicationOutcome
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.models.drawing.StoredExchange
import ink.knowledge.repository.drawing.DrawingRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.hash.sha256
import org.slf4j.LoggerFactory
import java.io.IOException
import java.util.UUID
import java.util.concurrent.ConcurrentHashMap

/** Creates or replaces whole vault files; a write by another program wins. */
class ExchangeService(
    private val files: FileService,
    private val exchanges: DrawingRepository,
    private val publisher: PublicationService,
) {
    private val log = LoggerFactory.getLogger(ExchangeService::class.java)

    /** The hash core last wrote to each file. */
    private val written = ConcurrentHashMap<String, String>()

    /** Creates the file unless another program did first. */
    fun create(
        path: String,
        content: ByteArray,
    ) {
        if (!publisher.create(path, content) && files.newFile(path) != null) throw unsaved(path)
    }

    /** Throws when a displaced external write is not [readable] yet. */
    fun exchange(
        path: String,
        expected: ByteArray,
        candidate: ByteArray,
        readable: (ByteArray) -> Boolean,
    ) {
        val exchange = StoredExchange(path, UUID.randomUUID().toString(), sha256(expected), sha256(candidate))
        exchanges.open(exchange)
        val outcome = publisher.publish(path, exchange.attemptId, expected, candidate)
        settle(exchange, readable)
        if (outcome == PublicationOutcome.PUBLISHED) prune(exchange)
    }

    /** Finishes the exchange an earlier save left open, if any. */
    fun settle(path: String) {
        exchanges.unsettled(path)?.let { exchange -> settle(exchange) { true } }
    }

    fun unsaved(path: String) = ConflictException("File could not be saved, send it again: $path")

    /** Puts back an external write the exchange displaced, or throws. */
    private tailrec fun settle(
        exchange: StoredExchange,
        readable: (ByteArray) -> Boolean,
    ) {
        val path = exchange.path
        val external = publisher.slot(exchange.attemptId)?.takeUnless { sha256(it) in setOf(exchange.baseHash, exchange.candidateHash) }
        val live = files.read(path)
        if (external == null || sha256(live) != exchange.candidateHash) return exchanges.close(path)
        // Its writer may still be busy, so the next save restores it
        if (!readable(external)) throw unsaved(path)
        val restore = StoredExchange(path, UUID.randomUUID().toString(), exchange.candidateHash, sha256(external))
        publisher.publish(path, restore.attemptId, live, external)
        if (sha256(files.read(path)) == exchange.candidateHash) throw unsaved(path)
        exchanges.open(restore)
        settle(restore, readable)
    }

    /** Lets the copy of a version core wrote expire. */
    private fun prune(latest: StoredExchange) {
        val written = written.put(latest.path, latest.candidateHash)
        try {
            if (written == latest.baseHash) publisher.expire(latest.attemptId, latest.baseHash)
            publisher.sweep()
        } catch (e: IllegalStateException) {
            log.warn("Recovery copies stay", e)
        } catch (e: IOException) {
            log.warn("Recovery copies stay", e)
        }
    }
}
