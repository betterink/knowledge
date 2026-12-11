package ink.knowledge.configuration.core

import org.flywaydb.core.Flyway
import java.nio.file.Path

fun migrateDatabase(directory: Path) {
    Flyway
        .configure()
        .dataSource("jdbc:sqlite:${directory.resolve("knowledge.db")}", null, null)
        .load()
        .migrate()
}
