package ink.knowledge.service.base

import ink.knowledge.models.base.BaseDefinition
import ink.knowledge.models.base.TableView
import ink.knowledge.service.page.FrontmatterParser
import org.junit.Assume.assumeTrue
import java.nio.file.Files
import java.nio.file.Path
import kotlin.io.path.extension
import kotlin.io.path.readText
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** Reads the operator's real vault, `~/docs`, without writing to it. Skipped when it is absent. */
class DocsVaultBasesTest {
    private val docs = Path.of(System.getProperty("user.home"), "docs")

    private fun files(extension: String): List<Path> {
        assumeTrue("~/docs is absent", Files.isDirectory(docs.resolve(".obsidian")))
        return Files.walk(docs).use { paths ->
            paths.filter { it.extension == extension && ".obsidian" !in it.map(Path::toString) }.toList()
        }
    }

    @Test
    fun everyBaseParsesIntoSupportedTableViews() {
        val bases = files("base")
        assertTrue(bases.isNotEmpty())
        val unsupported =
            bases.flatMap { path ->
                val base = assertIs<BaseDefinition.Valid>(BaseParser.parse(path.readText()), "$path")
                base.views.filter { it !is TableView }.map { "$path#${it.name}: $it" }
            }
        assertEquals(emptyList(), unsupported)
    }

    @Test
    fun everyPageFrontmatterReadsWithoutThrowing() {
        val pages = files("md")
        assertTrue(pages.isNotEmpty())
        pages.forEach { FrontmatterParser.parse(it.readText()) }
    }
}
