package ink.knowledge.util.factory

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.configuration.properties.ConversionProperties
import ink.knowledge.models.conflict.StoredResolution
import ink.knowledge.models.conversion.Ambiguous
import ink.knowledge.models.conversion.Choice
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.ReviewableEdit
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PenSample
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.service.conversion.ApplicationService
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.NoteService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.hash.sha256
import org.jetbrains.exposed.v1.jdbc.Database
import java.nio.file.Files
import java.nio.file.attribute.BasicFileAttributes
import java.sql.DriverManager
import java.util.UUID

/** A writable vault with one note and a recognition to apply to it. */
abstract class ApplicationFixture {
    protected val tasks = "- [ ] ship\n- [ ] test\n- [ ] deploy\n"
    protected val root = VaultFactory.create().also { Files.writeString(it.resolve("Tasks.md"), tasks) }
    protected val vault = VaultFactory.properties(root).let { it.copy(excluded = it.excluded + ".write-recovery") }
    protected val files = FileService(vault)
    protected val directory = Files.createTempDirectory("conversions")
    protected val publisher = PublicationService(files, vault, ConversionProperties(System.getProperty("publicationHelper")))
    protected val database = openDatabase(directory)
    protected val repository = ConversionRepository(database)
    protected val publications = PublicationRepository(database)
    protected val conflicts = ConflictRepository(database)
    protected val note = root.resolve("Tasks.md")
    protected val journal = journal(database, publisher)
    protected val service = ApplicationService(files, repository, publications, conflicts, journal)
    protected val base = files.version("Tasks.md").hash
    protected val ship = tick("ship")
    protected val test = tick("test")
    protected val deploy = tick("deploy")
    protected val choice = Ambiguous("choice", listOf(Choice("test", test), Choice("deploy", deploy)))

    protected fun transformations(vararg origins: String) = changes(*origins).transformations

    protected fun changes(vararg origins: String) = NoteService(files, publications, conflicts).changes("Tasks.md", origins.toSet())

    protected fun restarted(exchange: PublicationService = publisher) =
        openDatabase(directory).let {
            ApplicationService(
                files,
                ConversionRepository(it),
                PublicationRepository(it),
                ConflictRepository(it),
                journal(it, exchange),
            )
        }

    protected fun recover() = journal(openDatabase(directory), publisher).recover()

    protected fun journal(
        database: Database,
        exchange: PublicationService,
    ) = JournalService(files, ConversionRepository(database), PublicationRepository(database), ConflictRepository(database), exchange)

    protected fun attempt(
        candidate: String,
        proposal: Proposal,
        expected: String = tasks,
        resolution: StoredResolution? = null,
    ) = StoredPublication(
        UUID.randomUUID().toString(),
        "request",
        "Tasks.md",
        expected,
        candidate,
        listOf(SelectedEdit(proposal.proposalId, proposal.proposalId)),
    ).also {
        publications.transaction {
            publications.prepare(it)
            resolution?.let { decided -> conflicts.recordResolution(decided.copy(publicationId = it.publicationId)) }
        }
    }

    protected fun exchange(
        attempt: StoredPublication,
        live: String,
    ) = publisher.publish("Tasks.md", attempt.publicationId, live.encodeToByteArray(), attempt.candidate.encodeToByteArray())

    protected fun recorded() =
        DriverManager
            .getConnection("jdbc:sqlite:${directory.resolve("knowledge.db")}")
            .use { connection ->
                val rows = connection.createStatement().executeQuery("SELECT conflict_id FROM conflicts")
                generateSequence { if (rows.next()) rows.getString(1) else null }.toList()
            }.mapNotNull { conflicts.find(it) }

    protected fun companions() = Files.list(root).use { files -> files.filter { "conflict-" in it.fileName.toString() }.toList() }

    protected fun fileKey() = Files.readAttributes(note, BasicFileAttributes::class.java).fileKey()

    protected fun recognised(vararg edits: ReviewableEdit) = Recognised("all", edits.toList(), emptyList())

    protected fun tick(label: String): Proposal {
        val box = tasks.indexOf("[ ] $label")
        val splices = listOf(Splice(box, box + 3, "[x]"))
        return Proposal(
            label,
            base,
            listOf("$label-stroke"),
            splices,
            sha256(applySplices(tasks, splices).encodeToByteArray()),
            emptyList(),
        )
    }

    protected fun ticked(vararg labels: String) = labels.fold(tasks) { note, label -> note.replace("[ ] $label", "[x] $label") }

    protected fun insert(
        outcome: GroupOutcome,
        requestId: String = "request",
        revision: Long = 1,
    ) = ConversionRepository(openDatabase(directory)).transaction {
        insert(requestId, ConversionRequest(requestId, "Tasks.md", base, listOf(group(revision))), listOf(outcome), tasks)
    }

    protected fun group(revision: Long) =
        InkGroup(
            "ink",
            revision,
            emptyList(),
            listOf(Stroke("stroke", listOf(PenSample(0.0, 0.0, 0, 0.5)))),
            CaptureFrame(ContentRect(0.0, 0.0, 1.0, 1.0), 1.0, PngImage("ink"), PngImage("page")),
        )

    protected fun appliedTasks() = Files.readString(note)
}
