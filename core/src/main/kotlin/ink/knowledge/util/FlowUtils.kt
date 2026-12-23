package ink.knowledge.util

import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.channelFlow
import kotlinx.coroutines.launch

/** Emits values until [stop] returns, even while none arrive. */
internal fun <T> Flow<T>.takeUntil(stop: suspend () -> Unit): Flow<T> =
    channelFlow {
        val values = launch { collect { send(it) } }
        stop()
        values.cancel()
    }
