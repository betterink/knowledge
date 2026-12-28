package ink.knowledge.service.vault

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.Files
import java.nio.file.LinkOption
import java.nio.file.Path
import kotlin.test.Test
import kotlin.test.assertTrue

/** Every request path up to [DEPTH] segments over [TOKENS] obeys the vault policy. */
class FileServicePathPolicyTest {
    private val parent = Files.createTempDirectory("policy")
    private val root = VaultFactory.create(Files.createDirectories(parent.resolve("vault")))
    private val properties = VaultFactory.properties(root)
    private val service = FileService(properties)

    init {
        val outside = Files.createDirectories(parent.resolve("outside"))
        Files.writeString(outside.resolve("secret.md"), "secret")
        Files.createDirectories(root.resolve(".claude"))
        Files.writeString(root.resolve(".claude/CLAUDE.md"), "excluded")
        Files.createDirectories(root.resolve(".write-recovery"))
        Files.writeString(root.resolve(".write-recovery/secret.md"), "displaced")
        listOf(outside, root.resolve("A"), root.resolve(".claude")).forEach { Files.writeString(it.resolve("Set.excalidrawlib"), "$it") }
        Files.createSymbolicLink(root.resolve("Escape.md"), outside.resolve("secret.md"))
        Files.createSymbolicLink(root.resolve("LinkDir"), outside)
        Files.createSymbolicLink(root.resolve("Hidden"), root.resolve(".claude"))
        Files.createSymbolicLink(root.resolve("Up"), parent)
    }

    @Test
    fun servesOnlyAllowedVaultFiles() {
        val allowed = allowedFiles()
        val violations =
            paths()
                .mapNotNull { path ->
                    val bytes =
                        try {
                            service.read(path)
                        } catch (_: NotFoundException) {
                            return@mapNotNull null
                        } catch (_: IllegalArgumentException) {
                            return@mapNotNull null
                        }
                    val served = root.resolve(path).normalize()
                    if (allowed.none { Files.isSameFile(it, served) }) "$path -> ${served.toRealPath()} (${bytes.size} bytes)" else null
                }.toList()
        assertTrue(violations.isEmpty(), "Served outside policy:\n" + violations.take(20).joinToString("\n"))
    }

    @Test
    fun createsOnlyInAllowedVaultFolders() {
        val violations =
            paths()
                .mapNotNull { path ->
                    val file =
                        try {
                            service.newFile(path) ?: return@mapNotNull null
                        } catch (_: IllegalArgumentException) {
                            return@mapNotNull null
                        }
                    val folder = generateSequence(file.parent) { it.parent }.first { Files.exists(it, LinkOption.NOFOLLOW_LINKS) }
                    val inside = folder.toRealPath() == folder && folder.startsWith(service.root)
                    val named = service.root.relativize(file).toString() == path && FileFormat.of(path) != FileFormat.UNKNOWN
                    val excluded = path.split('/').any { segment -> properties.excluded.any { it.equals(segment, ignoreCase = true) } }
                    path.takeUnless { inside && named && !excluded && !Files.exists(file, LinkOption.NOFOLLOW_LINKS) }
                }.toList()
        assertTrue(violations.isEmpty(), "Would create outside policy:\n" + violations.take(20).joinToString("\n"))
    }

    /** Regular non-symlink files under the vault, outside excluded folders, in a known format. */
    private fun allowedFiles(): List<Path> =
        Files.walk(root).use { stream ->
            stream
                .filter { Files.isRegularFile(it, LinkOption.NOFOLLOW_LINKS) }
                .filter { file -> root.relativize(file).none { it.toString() in properties.excluded } }
                .filter { FileFormat.of(it.fileName.toString()) != FileFormat.UNKNOWN }
                .toList()
        }

    private fun paths(): Sequence<String> =
        (1..DEPTH)
            .asSequence()
            .flatMap { depth ->
                (1..depth).fold(sequenceOf(emptyList<String>())) { acc, _ -> acc.flatMap { prefix -> TOKENS.map { prefix + it } } }
            }.map { it.joinToString("/") }

    private companion object {
        const val DEPTH = 4
        val TOKENS =
            listOf(
                "",
                ".",
                "..",
                "A",
                "Same.md",
                "Set.excalidrawlib",
                ".claude",
                ".CLAUDE",
                "CLAUDE.md",
                ".write-recovery",
                "Escape.md",
                "LinkDir",
                "secret.md",
                "Hidden",
                "Up",
                "vault",
            )
    }
}
