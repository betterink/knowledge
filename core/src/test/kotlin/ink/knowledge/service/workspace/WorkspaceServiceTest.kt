package ink.knowledge.service.workspace

import ink.knowledge.models.workspace.Workspace
import ink.knowledge.models.workspace.node.Attachment
import ink.knowledge.models.workspace.node.Base
import ink.knowledge.models.workspace.node.Diagram
import ink.knowledge.models.workspace.node.Document
import ink.knowledge.models.workspace.node.Folder
import ink.knowledge.models.workspace.node.Image
import ink.knowledge.models.workspace.node.Node
import ink.knowledge.models.workspace.node.Page
import ink.knowledge.models.workspace.node.Plain
import ink.knowledge.models.workspace.node.Unreadable
import ink.knowledge.models.workspace.node.Video
import ink.knowledge.service.vault.FileService
import ink.knowledge.util.factory.MediaFactory
import ink.knowledge.util.factory.VaultFactory
import java.nio.file.Files
import java.nio.file.Path
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs
import kotlin.test.assertNull

class WorkspaceServiceTest {
    private val workspace = load(VaultFactory.create())

    private fun load(root: Path): Workspace {
        val fileService = FileService(VaultFactory.properties(root))
        return WorkspaceService(fileService).load(fileService.scan().index)
    }

    private fun node(path: String): Node = flatten(workspace.root).single { it.path == path }

    private fun flatten(folder: Folder): List<Node> = folder.children.flatMap { if (it is Folder) listOf(it) + flatten(it) else listOf(it) }

    @Test
    fun rootListsFoldersFirstThenFilesByName() {
        assertEquals(listOf("A", "B", "Empty", "Projects", "Home", "Notes"), workspace.root.children.map { it.name })
        assertNull(workspace.root.parent)
        assertEquals("", node("Home.md").parent)
    }

    @Test
    fun mapsFormatsToNodeKinds() {
        assertIs<Page>(node("Home.md"))
        assertIs<Diagram>(node("Projects/Diagram.excalidraw.md"))
        assertIs<Base>(node("Notes.base"))
        assertIs<Attachment>(node("Projects/image.png"))
        assertEquals("Diagram", node("Projects/Diagram.excalidraw.md").name)
    }

    @Test
    fun attachmentsCarryMetadata() {
        val root = VaultFactory.create()
        Files.write(root.resolve("Photo.png"), MediaFactory.image("png", 40, 30))
        Files.write(root.resolve("Slides.pdf"), MediaFactory.pdf(3))
        Files.write(root.resolve("Clip.mp4"), MediaFactory.mp4(640, 480, 25))
        Files.write(root.resolve("Book.epub"), MediaFactory.pdf(1))
        val attachments = flatten(load(root).root).filterIsInstance<Attachment>()
        assertEquals(
            mapOf(
                "Book.epub" to Plain,
                "Clip.mp4" to Video(640, 480, 25),
                "Photo.png" to Image(40, 30),
                "Projects/image.png" to Unreadable,
                "Slides.pdf" to Document(3),
            ),
            attachments.associate { it.path to it.metadata },
        )
    }

    @Test
    fun titleIsFirstHeadingOutsideFrontmatter() {
        assertEquals("Home Page", (node("Home.md") as Page).title)
        assertEquals("Same", (node("A/Same.md") as Page).title)
    }

    @Test
    fun titleSkipsHeadingInsideMismatchedFence() {
        val root = VaultFactory.create()
        Files.writeString(root.resolve("Fenced.md"), "```\n~~~\n# Hidden\n```\n# Actual\n")
        val loaded = load(root)
        assertEquals("Actual", (flatten(loaded.root).single { it.path == "Fenced.md" } as Page).title)
    }

    @Test
    fun titleSkipsYamlCommentInCrlfFrontmatter() {
        val root = VaultFactory.create()
        Files.writeString(root.resolve("Crlf.md"), "---\r\n# comment\r\ntags: [a]\r\n---\r\n# Real\r\n")
        val loaded = load(root)
        assertEquals("Real", (flatten(loaded.root).single { it.path == "Crlf.md" } as Page).title)
    }

    @Test
    fun folderNoteIsSameNamePage() {
        assertEquals("Projects/Projects.md", (node("Projects") as Folder).folderNote?.path)
        assertNull((node("A") as Folder).folderNote)
    }

    @Test
    fun linksAreResolved() {
        val home = (node("Home.md") as Page).links.map { it.target }
        assertEquals(listOf("Notes.base", null, "Home.md"), home)

        val projects = (node("Projects/Projects.md") as Page).links.map { it.target }
        assertEquals(listOf("Home.md", "Projects/Diagram.excalidraw.md", "Projects/image.png", "Home.md"), projects)

        assertEquals("A/Same.md", (node("A/Other.md") as Page).links.single().target)
        assertEquals("Home.md", (node("Projects/Diagram.excalidraw.md") as Diagram).links.single().target)
    }
}
