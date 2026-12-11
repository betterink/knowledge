package ink.knowledge.configuration.core

import java.nio.file.Files
import java.sql.DriverManager
import kotlin.test.Test
import kotlin.test.assertTrue

class DatabaseTest {
    @Test
    fun migrationCreatesDatabaseBesideIdentity() {
        val directory = Files.createTempDirectory("database-test")
        try {
            migrateDatabase(directory)
            migrateDatabase(directory)
            val tables =
                DriverManager.getConnection("jdbc:sqlite:${directory.resolve("knowledge.db")}").use { connection ->
                    connection.metaData.getTables(null, null, "flyway_schema_history", null).use { it.next() }
                }
            assertTrue(tables)
        } finally {
            directory.toFile().deleteRecursively()
        }
    }
}
