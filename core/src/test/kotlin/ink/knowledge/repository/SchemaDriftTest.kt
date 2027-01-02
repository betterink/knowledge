package ink.knowledge.repository

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.repository.conflict.ConflictResolutions
import ink.knowledge.repository.conflict.Conflicts
import ink.knowledge.repository.conversion.ApplicationTargets
import ink.knowledge.repository.conversion.Applications
import ink.knowledge.repository.conversion.ConversionGroups
import ink.knowledge.repository.conversion.ConversionJobs
import ink.knowledge.repository.device.Devices
import ink.knowledge.repository.drawing.DrawingExchanges
import ink.knowledge.repository.publication.ApplicationRequests
import ink.knowledge.repository.publication.EditReceipts
import ink.knowledge.repository.publication.PublicationEdits
import ink.knowledge.repository.publication.Publications
import ink.knowledge.repository.vault.FileIdentities
import ink.knowledge.repository.vault.NoteSources
import ink.knowledge.repository.vault.SourceRevisions
import org.jetbrains.exposed.v1.jdbc.SchemaUtils
import org.jetbrains.exposed.v1.jdbc.transactions.transaction
import org.jetbrains.exposed.v1.migration.jdbc.MigrationUtils
import java.nio.file.Files
import kotlin.test.Test
import kotlin.test.assertEquals

private val tables =
    arrayOf(
        Devices,
        ConversionJobs,
        ConversionGroups,
        ApplicationTargets,
        Applications,
        FileIdentities,
        NoteSources,
        Publications,
        PublicationEdits,
        Conflicts,
        EditReceipts,
        ApplicationRequests,
        ConflictResolutions,
        SourceRevisions,
        DrawingExchanges,
    )

class SchemaDriftTest {
    private val database = openDatabase(Files.createTempDirectory("schema-drift"))

    @Test
    fun tableObjectsMatchFlywaySchema() =
        transaction(database) {
            val statements =
                MigrationUtils.statementsRequiredForDatabaseMigration(*tables, withLogs = false) +
                    MigrationUtils.dropUnmappedColumnsStatements(*tables, withLogs = false) +
                    MigrationUtils.dropUnmappedIndices(*tables, withLogs = false)
            assertEquals(emptyList(), statements, "Table objects differ from the Flyway schema; align them with a migration")
        }

    @Test
    fun everyFlywayTableHasATableObject() =
        transaction(database) {
            val missing =
                SchemaUtils.listTables().map { it.substringAfterLast('.') }.toSet() - "flyway_schema_history" -
                    tables.map { it.tableName }.toSet()
            assertEquals(emptySet(), missing, "Map each table in a repository and list it in SchemaDriftTest")
        }
}
