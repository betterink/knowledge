package ink.knowledge.configuration.core

import org.flywaydb.core.Flyway
import org.sqlite.SQLiteDataSource
import java.nio.file.Path
import javax.sql.DataSource

fun openDatabase(directory: Path): DataSource =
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
        }
