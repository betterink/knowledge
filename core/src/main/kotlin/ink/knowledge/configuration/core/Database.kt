package ink.knowledge.configuration.core

import org.flywaydb.core.Flyway
import org.jetbrains.exposed.v1.core.DatabaseConfig
import org.jetbrains.exposed.v1.jdbc.Database
import org.sqlite.SQLiteDataSource
import java.nio.file.Path

fun openDatabase(directory: Path): Database =
    SQLiteDataSource()
        .apply {
            url = "jdbc:sqlite:${directory.resolve("knowledge.db")}"
            setTransactionMode("IMMEDIATE")
        }.also {
            Flyway
                .configure()
                .dataSource(it)
                .load()
                .migrate()
        }.let { Database.connect(it, databaseConfig = DatabaseConfig { defaultMaxAttempts = 1 }) }
