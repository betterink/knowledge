package ink.knowledge.util.vault

import ink.knowledge.models.vault.FileIdentity
import ink.knowledge.models.vault.VaultScan
import java.util.UUID

/** IDs for [scan]: kept by path, else by unique file key with same name or hash, then unique hash. */
internal fun matchIdentities(
    previous: Map<String, FileIdentity>,
    scan: VaultScan,
): Map<String, FileIdentity> {
    val files = scan.index.files
    val vanished = previous - files.keys
    val added = files.keys - previous.keys
    val byKey =
        pairs(vanished.mapValues { it.value.fileKey }, added.associateWith { scan.fileKeys[it] }).filter { (path, from) ->
            path.substringAfterLast('/') == from.substringAfterLast('/') || files.getValue(path).hash == vanished.getValue(from).hash
        }
    val byHash =
        pairs((vanished - byKey.values).mapValues { it.value.hash }, (added - byKey.keys).associateWith { files.getValue(it).hash })
    val moved = (byKey + byHash).mapValues { previous.getValue(it.value).id }
    return files.mapValues { (path, version) ->
        FileIdentity(previous[path]?.id ?: moved[path] ?: UUID.randomUUID().toString(), scan.fileKeys[path], version.hash)
    }
}

/** New path -> vanished path, for values exactly one path on each side holds. */
private fun pairs(
    vanished: Map<String, String?>,
    added: Map<String, String?>,
): Map<String, String> =
    vanished.unique().let { from ->
        added.unique().mapNotNull { (value, path) -> from[value]?.let { path to it } }.toMap()
    }

/** Value -> path for each non-null value held by exactly one path. */
private fun Map<String, String?>.unique(): Map<String, String> =
    entries
        .mapNotNull { (path, value) -> value?.let { it to path } }
        .groupBy({ it.first }, { it.second })
        .filterValues { it.size == 1 }
        .mapValues { it.value.single() }
