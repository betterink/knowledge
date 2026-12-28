package ink.knowledge.service.vault

import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.vault.ScannedFile
import ink.knowledge.models.vault.VaultIndex
import ink.knowledge.models.vault.VaultScan
import ink.knowledge.util.hash.sha256
import java.nio.file.FileVisitResult
import java.nio.file.Files
import java.nio.file.LinkOption.NOFOLLOW_LINKS
import java.nio.file.Path
import java.nio.file.SimpleFileVisitor
import java.nio.file.attribute.BasicFileAttributes

/**
 * File store parsing service
 * Will walk the root vault to consume & build the structure of the entire workspace
 */
class FileService(
    private val properties: VaultProperties,
) {
    val root: Path = validateVaultRoot(Path.of(properties.root).toAbsolutePath().normalize())

    // ------ Public read operations ------

    /** Every allowed folder, file version and file key, reusing [previous] hashes when size and mtime match. */
    fun scan(previous: VaultIndex? = null): VaultScan {
        val folders = mutableListOf<String>()
        val files = mutableMapOf<String, ScannedFile>()
        val fileKeys = mutableMapOf<String, String>()
        Files.walkFileTree(
            root,
            object : SimpleFileVisitor<Path>() {
                override fun preVisitDirectory(
                    dir: Path,
                    attrs: BasicFileAttributes,
                ): FileVisitResult {
                    if (dir == root) return FileVisitResult.CONTINUE
                    if (dir.fileName.toString() in properties.excluded) return FileVisitResult.SKIP_SUBTREE
                    folders += relativize(dir)
                    return FileVisitResult.CONTINUE
                }

                override fun visitFile(
                    file: Path,
                    attrs: BasicFileAttributes,
                ): FileVisitResult {
                    if (attrs.isRegularFile && isAllowed(file.fileName.toString())) {
                        val path = relativize(file)
                        val known = previous?.files?.get(path)
                        val unchanged = known?.size == attrs.size() && known.modified == attrs.lastModifiedTime().toMillis()
                        files[path] = if (unchanged) ScannedFile(known.hash, known.size, known.modified) else version(path)
                        attrs.fileKey()?.let { fileKeys[path] = it.toString() }
                    }
                    return FileVisitResult.CONTINUE
                }
            },
        )
        return VaultScan(folders.sorted(), files.toSortedMap(), fileKeys)
    }

    fun read(path: String): ByteArray = Files.readAllBytes(existingFile(path))

    fun version(path: String): ScannedFile {
        val file = existingFile(path)
        val size = Files.size(file)
        val modified = Files.getLastModifiedTime(file).toMillis()
        return ScannedFile(
            hash = Files.newInputStream(file).use(::sha256),
            size = size,
            modified = modified,
        )
    }

    fun rootName(): String = root.fileName?.toString().orEmpty()

    // Validates a vault based on expected characteristics (ie. .obsidian file)
    private fun validateVaultRoot(path: Path): Path {
        require(Files.isDirectory(path)) { "vault.root (VAULT_ROOT) is not an existing directory: $path" }
        require(
            Files.isDirectory(path.resolve(".obsidian")),
        ) { "vault.root (VAULT_ROOT) is not an Obsidian vault, no .obsidian folder: $path" }
        return path.toRealPath()
    }

    /** Applies the path policy and returns the existing allowed file. */
    fun existingFile(path: String): Path {
        val file = resolve(path)
        if (!Files.isRegularFile(file) || !isAllowed(file.fileName.toString())) {
            throw NotFoundException("File not found: $path")
        }
        val realRoot = root.toRealPath()
        val real = file.toRealPath()
        require(real.startsWith(realRoot)) { "Path escapes the vault: $path" }
        require(realRoot.relativize(real).none { it.toString() in properties.excluded }) { "Path is excluded: $path" }
        return file
    }

    /** Applies the path policy and returns where a missing file can be created, or null when it exists. */
    fun newFile(path: String): Path? {
        val file = resolve(path)
        require(root.relativize(file).toString() == path && isAllowed(file.fileName.toString())) { "Not a file path: $path" }
        require(path.split('/').none { segment -> properties.excluded.any { it.equals(segment, ignoreCase = true) } }) {
            "Path is excluded: $path"
        }
        if (Files.exists(file, NOFOLLOW_LINKS)) return null
        val folder = generateSequence(file.parent) { it.parent }.first { Files.exists(it, NOFOLLOW_LINKS) }
        require(Files.isDirectory(folder, NOFOLLOW_LINKS) && folder.toRealPath() == folder) { "Not a vault folder: $path" }
        return file
    }

    /** Applies the path policy and returns the absolute path. */
    private fun resolve(path: String): Path {
        val segments = path.split('/')
        require(!path.startsWith('/') && !Path.of(path).isAbsolute) { "Absolute paths are not allowed: $path" }
        require(".." !in segments) { "Parent segments are not allowed: $path" }
        require(segments.none { it in properties.excluded }) { "Path is excluded: $path" }
        val resolved = root.resolve(path).normalize()
        require(resolved.startsWith(root)) { "Path escapes the vault: $path" }
        return resolved
    }

    private fun isAllowed(fileName: String): Boolean = fileName !in properties.excluded && FileFormat.of(fileName) != FileFormat.UNKNOWN

    private fun relativize(path: Path): String = root.relativize(path).joinToString("/")
}
