package ink.knowledge.configuration.core

import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.conversion.retainedSource
import org.flywaydb.core.Flyway
import java.nio.file.Files
import java.sql.DriverManager
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class DatabaseTest {
    @Test
    fun migrationCreatesDatabaseBesideIdentity() {
        val directory = Files.createTempDirectory("database-test")
        try {
            openDatabase(directory)
            openDatabase(directory)
            val tables =
                DriverManager.getConnection("jdbc:sqlite:${directory.resolve("knowledge.db")}").use { connection ->
                    connection.metaData.getTables(null, null, "flyway_schema_history", null).use { it.next() }
                }
            assertTrue(tables)
        } finally {
            directory.toFile().deleteRecursively()
        }
    }

    @Test
    fun noteSourcesAreSeededOnlyFromUndamagedJobs() {
        val directory = Files.createTempDirectory("database-test")
        val url = "jdbc:sqlite:${directory.resolve("knowledge.db")}"
        try {
            Flyway
                .configure()
                .dataSource(url, null, null)
                .target("5")
                .load()
                .migrate()
            DriverManager.getConnection(url).use { connection ->
                connection.prepareStatement("INSERT INTO conversion_jobs (job_id, request_id, request, source) VALUES (?, ?, ?, ?)").use {
                    listOf("Clean.md" to "caf\u00E9", "Damaged.md" to "caf\uFFFD").forEach { (path, source) ->
                        it.setString(1, path)
                        it.setString(2, path)
                        it.setString(3, """{"notePath":"$path","baseSourceHash":"AB"}""")
                        it.setString(4, source)
                        it.executeUpdate()
                    }
                }
            }
            ConversionRepository(openDatabase(directory)).transaction {
                assertEquals("caf\u00E9", retainedSource("Clean.md", "ab"))
                assertEquals(null, retainedSource("Damaged.md", "ab"))
            }
        } finally {
            directory.toFile().deleteRecursively()
        }
    }
}
