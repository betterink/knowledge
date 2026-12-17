package ink.knowledge.repository

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.JdbcTransaction
import org.jetbrains.exposed.v1.jdbc.transactions.suspendTransaction

/** Runs [block] in one transaction on the IO dispatcher. */
suspend fun <T> Database.ioTransaction(block: JdbcTransaction.() -> T): T =
    withContext(Dispatchers.IO) { suspendTransaction(this@ioTransaction) { block() } }
