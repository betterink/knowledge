package ink.knowledge.service.vault

import ink.knowledge.exceptions.NotFoundException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.consumeEach
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.currentCoroutineContext
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.runInterruptible
import kotlinx.coroutines.withContext
import org.slf4j.LoggerFactory
import java.io.IOException
import java.nio.file.FileSystems
import java.nio.file.NoSuchFileException
import java.nio.file.Path
import java.nio.file.StandardWatchEventKinds.ENTRY_CREATE
import java.nio.file.StandardWatchEventKinds.ENTRY_DELETE
import java.nio.file.StandardWatchEventKinds.ENTRY_MODIFY
import java.nio.file.WatchKey
import java.nio.file.WatchService
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds

private val log = LoggerFactory.getLogger(VaultWatcherService::class.java)

/** Reconciles the vault on file events and on a fixed rescan interval. */
class VaultWatcherService(
    private val root: Path,
    private val state: VaultStateService,
    private val rescan: Duration,
) {
    suspend fun run(): Unit =
        withContext(Dispatchers.IO) {
            FileSystems.getDefault().newWatchService()
        }.use { service ->
            coroutineScope {
                val signals = Channel<Unit>(Channel.CONFLATED)
                val keys = mutableMapOf<String, WatchKey>()
                register(service, keys)
                launch { watch(service, signals) }
                launch {
                    while (isActive) {
                        delay(rescan)
                        signals.trySend(Unit)
                    }
                }
                signals.consumeEach {
                    delay(SETTLE)
                    signals.tryReceive()
                    try {
                        state.reconcile()
                    } catch (_: NoSuchFileException) {
                        signals.trySend(Unit)
                        return@consumeEach
                    } catch (_: NotFoundException) {
                        signals.trySend(Unit)
                        return@consumeEach
                    } catch (e: Exception) {
                        currentCoroutineContext().ensureActive()
                        log.warn("Vault reconcile failed, retrying on the next change or rescan", e)
                        return@consumeEach
                    }
                    register(service, keys)
                }
            }
        }

    private suspend fun watch(
        service: WatchService,
        signals: Channel<Unit>,
    ) {
        // Continuously watch in a background threat until service shuts down
        while (true) {
            val key = runInterruptible(Dispatchers.IO) { service.take() }
            key.pollEvents()
            key.reset()
            signals.trySend(Unit)
        }
    }

    /** Watches every indexed folder and drops keys for folders that are gone. */
    private fun register(
        service: WatchService,
        keys: MutableMap<String, WatchKey>,
    ) {
        val folders = state.snapshot.value.index.folders + ""
        keys.values.removeIf { !it.isValid }
        (keys.keys - folders.toSet()).forEach { keys.remove(it)?.cancel() }
        folders.filter { it !in keys }.forEach { folder ->
            try {
                keys[folder] = root.resolve(folder).register(service, ENTRY_CREATE, ENTRY_DELETE, ENTRY_MODIFY)
            } catch (_: IOException) {
                // Changed since the scan, retried on the next one
            }
        }
    }

    private companion object {
        val SETTLE = 300.milliseconds
    }
}
