package ink.knowledge.util.factory

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.VaultProperties
import ink.knowledge.repository.vault.FileIdentityRepository
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.VaultStateService
import ink.knowledge.service.workspace.WorkspaceService
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.getAs
import java.nio.file.Files
import java.nio.file.Path

object VaultFactory {
    /** Shipped `vault` config with the root pointed at [root]. */
    fun properties(root: Path = create()): VaultProperties =
        ApplicationConfig("application.conf").property("vault").getAs<VaultProperties>().copy(root = root.toString())

    /** State over [root], storing file IDs in the database under [database]. */
    fun state(
        root: Path,
        database: Path = Files.createTempDirectory("database"),
    ): VaultStateService =
        FileService(properties(root)).let {
            VaultStateService(it, WorkspaceService(it), FileIdentityRepository(openDatabase(database)))
        }

    /** Writes a small vault covering every node kind and link case. */
    fun create(root: Path = Files.createTempDirectory("vault")): Path {
        write(
            root,
            "Home.md",
            "---\ntitle: x\n# not a title\nurgent: 3\n---\n# Home Page\n![[Notes.base#Table]] [[Missing]] [[#Local]]\n",
        )
        write(
            root,
            "Projects/Projects.md",
            "[[Home|Start]] ![[Diagram.excalidraw]] ![[image.png|300]]\n```\n[[Ignored]]\n```\n| [[Home\\|Escaped]] |\n",
        )
        write(root, "Projects/Diagram.excalidraw.md", "## Text Elements\n[[Home]]\n")
        write(root, "Projects/image.png", "png")
        write(root, "Notes.base", NOTES_BASE)
        write(root, "Projects/Write.md", task("[[Home]]", "Doing", 2))
        write(root, "Projects/Review.md", task("[[Home]]", "Todo", 1))
        write(root, "Projects/Draft.md", task("[[Home]]", "Todo", 0))
        write(root, "Projects/Urgent.md", task("[[A/Other]]", "Todo", 4))
        write(root, "Projects/Old.md", task("[[Home]]", "Archived", 9))
        write(root, "Projects/Later.md", task("[[A/Other]]", "Todo", 5, "tags: [someday]\n"))
        write(root, "A/Same.md", "a")
        write(root, "A/Other.md", "[[Same]]")
        write(root, "B/Same.md", "b")
        write(root, ".obsidian/app.json", "{}")
        write(root, "notes.txt", "unknown format")
        Files.createDirectories(root.resolve("Empty"))
        return root
    }

    /** A task page; [extra] adds frontmatter lines. */
    fun task(
        project: String,
        status: String,
        priority: Int,
        extra: String = "",
    ): String = "---\nproject: \"$project\"\nstatus: $status\npriority: $priority\n$extra---\nTask body\n"

    /** Embedded on Home.md, which sets `urgent` for `this.urgent`. */
    const val NOTES_BASE =
        """filters:
  and:
    - file.inFolder("Projects")
    - not:
        - status == "Archived"
views:
  - type: table
    name: Table
    filters:
      or:
        - project == this
        - priority >= this.urgent && !file.hasTag("someday")
    order:
      - file.name
      - status
      - priority
    sort:
      - property: priority
        direction: DESC
    groupBy:
      property: status
      direction: ASC
    limit: 3
"""

    private fun write(
        root: Path,
        path: String,
        text: String,
    ) {
        val file = root.resolve(path)
        Files.createDirectories(file.parent)
        Files.writeString(file, text)
    }
}
