package ink.knowledge

import java.nio.file.Path
import kotlin.io.path.Path
import kotlin.io.path.extension
import kotlin.io.path.invariantSeparatorsPathString
import kotlin.io.path.nameWithoutExtension
import kotlin.io.path.readText
import kotlin.io.path.relativeTo
import kotlin.io.path.walk
import kotlin.test.Test
import kotlin.test.assertTrue

private val mainRoot = Path("src/main/kotlin/ink/knowledge")
private val testRoot = Path("src/test/kotlin/ink/knowledge")
private val databaseImports = listOf("java.sql.", "javax.sql.", "org.jetbrains.exposed.")

private val fileWrites =
    listOf("write", "move", "copy", "delete", "create", "newOutputStream", "newByteChannel").map { "Files.$it" } +
        listOf(".writeText(", ".writeBytes(", ".outputStream(", "ProcessBuilder(")

private class SourceFile(
    root: Path,
    file: Path,
) {
    val path = file.relativeTo(root).invariantSeparatorsPathString
    val name = file.nameWithoutExtension
    val lines = file.readText().lines()

    fun under(vararg folders: String) = folders.any { path.startsWith("$it/") }

    val topLevel: List<Declaration> =
        lines.mapNotNull {
            declaration.find(it)?.let { m ->
                Declaration(
                    m.groupValues[3],
                    "private" in m.groupValues[1],
                )
            }
        }

    /** @Serializable targets declared here, with their visibility. */
    val serializables: List<Declaration> =
        lines.withIndex().filter { it.value.trim().startsWith("@Serializable") }.map { (i, _) ->
            val target = lines.drop(i + 1).first { !it.trim().startsWith("@") }
            Declaration(target.trim(), "private " in target)
        }

    /** Data, enum, sealed and value classes at any nesting depth. */
    val dataTypes: List<Declaration> =
        lines.mapNotNull { line ->
            line.trim().split(" ").let { words ->
                words.indexOf("class").takeIf { it > 0 }?.let { i ->
                    words.take(i).takeIf { mods -> mods.any { it in dataKinds } && mods.all { it in modifiers } }?.let { mods ->
                        Declaration(words[i + 1].takeWhile { it.isLetterOrDigit() || it == '_' }, "private" in mods)
                    }
                }
            }
        }
}

private val dataKinds = setOf("data", "enum", "sealed", "value")
private val modifiers = dataKinds + setOf("public", "internal", "private", "protected", "abstract", "open", "inner")

private data class Declaration(
    val name: String,
    val private: Boolean,
)

private val declaration =
    Regex(
        """^((?:public|internal|private)\s+)?(?:(?:data|sealed|enum|abstract|open|value|suspend|inline)\s+)*(?:class|interface|object|fun|val|var|typealias)\s+([A-Za-z_][\w.]*\.)?([A-Za-z_]\w*)""",
    )

private fun sources(root: Path) =
    root
        .walk()
        .filter { it.extension == "kt" }
        .map { SourceFile(root, it) }
        .toList()

private class Rule(
    val id: String,
    val fix: String,
    val check: (SourceFile) -> Boolean,
)

class ArchitectureTest {
    private val main = sources(mainRoot)
    private val testNames = sources(testRoot).map { it.name }.toSet()
    private val dependencyConfig = main.single { it.name == "DependencyConfig" }.lines.joinToString("\n")

    private fun SourceFile.isService() = under("service")

    private val rules =
        listOf(
            Rule(
                "service-shape",
                "A file in service/ declares exactly one non-private top-level class, named after the file and ending in Service. " +
                    "Move pure helpers to util/<domain>/; keep single-use helpers private in the service file.",
            ) { file ->
                file.isService() &&
                    file.topLevel.filterNot { it.private }.map { it.name } != listOf(file.name).filter { it.endsWith("Service") }
            },
            Rule("service-location", "A class named *Service lives in service/<domain>/. Rename it or move it.") { file ->
                !file.isService() && file.topLevel.any { it.name.endsWith("Service") }
            },
            Rule(
                "service-registered",
                "Provide every service in DependencyConfig.kt; a class built per call is a util, not a service.",
            ) { file ->
                file.isService() &&
                    file.name.endsWith("Service") &&
                    "::${file.name}" !in dependencyConfig &&
                    "<${file.name}>" !in dependencyConfig
            },
            Rule("service-tested", "Add <Name>ServiceTest.kt for every service.") { file ->
                file.isService() && file.name.endsWith("Service") && "${file.name}Test" !in testNames
            },
            Rule("service-serializable", "service/ declares no @Serializable types. Move them to models/<domain>/.") { file ->
                file.isService() && file.serializables.isNotEmpty()
            },
            Rule(
                "model-location",
                "service/ and repository/ declare no non-private data, enum, sealed or value classes. " +
                    "Move them to models/<domain>/ (enums to enums/<domain>/), or make them private to the one file that uses them.",
            ) { file ->
                file.under("service", "repository") && file.dataTypes.any { !it.private }
            },
            Rule(
                "serializable-location",
                "A @Serializable type visible outside its file lives in models/<domain>/ (config classes in configuration/properties/).",
            ) { file ->
                !file.under("models", "configuration/properties") && file.serializables.any { !it.private }
            },
            Rule(
                "database-access",
                "Database access lives in repository/<domain>/. Move the query into a repository; " +
                    "only repository/, configuration/core/ and Application.kt import java.sql, javax.sql or Exposed.",
            ) { file ->
                !file.under("repository", "configuration/core") &&
                    file.path != "Application.kt" &&
                    file.lines.any { line -> databaseImports.any { line.startsWith("import $it") } }
            },
            Rule(
                "vault-writer",
                "Only PublicationService writes files or starts programs. Publish vault changes through it.",
            ) { file ->
                !file.under("configuration/core") &&
                    file.name != "PublicationService" &&
                    file.lines.any { line -> fileWrites.any { it in line } }
            },
            Rule(
                "separate-domains",
                "Applying edits and resolving conflicts never call each other. Share note writes through service/publication/.",
            ) { file ->
                (
                    file.under("service/conversion", "controller/conversion") &&
                        file.lines.any { it.startsWith("import ink.knowledge.service.conflict.") }
                ) ||
                    (
                        file.under("service/conflict", "controller/conflict") &&
                            file.lines.any { it.startsWith("import ink.knowledge.service.conversion.") }
                    )
            },
            Rule("layer-imports", "models/, util/ and enums/ never import service/, controller/ or configuration/.") { file ->
                file.under("models", "util", "enums") &&
                    file.lines.any {
                        it.startsWith("import ink.knowledge.service.") ||
                            it.startsWith("import ink.knowledge.controller.") ||
                            it.startsWith("import ink.knowledge.configuration.")
                    }
            },
        )

    @Test
    fun sourceLayoutFollowsConventions() {
        val broken = rules.flatMap { rule -> main.filter(rule.check).map { "${rule.id} ${it.path}\n    fix: ${rule.fix}" } }.sorted()
        assertTrue(broken.isEmpty(), "Layout violations:\n${broken.joinToString("\n")}")
    }
}
