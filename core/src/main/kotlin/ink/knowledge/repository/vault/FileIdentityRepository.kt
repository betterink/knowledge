package ink.knowledge.repository.vault

import ink.knowledge.models.vault.FileIdentity
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.batchInsert
import org.jetbrains.exposed.v1.jdbc.deleteAll
import org.jetbrains.exposed.v1.jdbc.selectAll
import org.jetbrains.exposed.v1.jdbc.transactions.transaction

class FileIdentityRepository(
    private val database: Database,
) {
    /** Every stored identity by path. */
    fun load(): Map<String, FileIdentity> =
        transaction(database) {
            FileIdentities.selectAll().associate {
                it[FileIdentities.path] to FileIdentity(it[FileIdentities.id], it[FileIdentities.fileKey], it[FileIdentities.hash])
            }
        }

    /** Replaces every stored identity in one transaction. */
    fun replace(identities: Map<String, FileIdentity>) {
        transaction(database) {
            FileIdentities.deleteAll()
            FileIdentities.batchInsert(identities.entries, shouldReturnGeneratedValues = false) { (path, identity) ->
                this[FileIdentities.id] = identity.id
                this[FileIdentities.path] = path
                this[FileIdentities.fileKey] = identity.fileKey
                this[FileIdentities.hash] = identity.hash
            }
        }
    }
}

internal object FileIdentities : Table("file_identities") {
    val id = text("id")
    val path = text("path")
    val fileKey = text("file_key").nullable()
    val hash = text("hash")

    override val primaryKey = PrimaryKey(id)
}
