package ink.knowledge.service.conversion

import ink.knowledge.configuration.core.openDatabase
import ink.knowledge.enums.conversion.PublicationState
import ink.knowledge.exceptions.ConflictException
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.models.conflict.ResolutionChoice
import ink.knowledge.models.conflict.StoredConflict
import ink.knowledge.models.conflict.StoredResolution
import ink.knowledge.models.conversion.ApplyRequest
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.ProposalState
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.SelectedEdit
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.StoredPublication
import ink.knowledge.models.geometry.ContentRect
import ink.knowledge.models.ink.CaptureFrame
import ink.knowledge.models.ink.PngImage
import ink.knowledge.repository.conflict.ConflictRepository
import ink.knowledge.repository.conversion.ConversionRepository
import ink.knowledge.repository.publication.PublicationRepository
import ink.knowledge.service.conflict.ConflictService
import ink.knowledge.service.publication.JournalService
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.PublicationService
import ink.knowledge.util.factory.VaultFactory
import org.jetbrains.exposed.v1.jdbc.Database
import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.StandardCopyOption.ATOMIC_MOVE
import java.nio.file.StandardOpenOption.WRITE
import java.nio.file.attribute.PosixFilePermissions
import java.sql.DriverManager
import java.util.UUID
import java.util.concurrent.CompletableFuture
import java.util.concurrent.Executor
import java.util.concurrent.TimeUnit
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertIs
import kotlin.test.assertTrue

/** Other writers and restarts at each step of one application. */
class ApplicationRacesTest {
    @Test
    fun anEditBeforeTheExchangeIsReviewable() =
        listOf(IN_PLACE, SAVE_BY_RENAME).forEach { writer ->
            Race().run {
                val receipt = racing(BEFORE, { applications.apply("ship") }) { writer(note) }
                assertEquals(ProposalState.APPLIED, receipt.proposals.single().state)
                assertSettled()
                assertEquals(DESKTOP, texts("SELECT proposed FROM conflicts").single())
                assertEquals(receipt, restarted().apply("ship"))
                assertEquals(listOf("$TASKS[]", "$DESKTOP[]", "$TICKED[\"ship\"]"), revisions())
            }
        }

    @Test
    fun anEditAfterTheExchangeIsNeverUndone() =
        listOf(IN_PLACE, SAVE_BY_RENAME).forEach { writer ->
            Race().run {
                val receipt = racing(AFTER, { applications.apply("ship") }) { writer(note) }
                assertSettled()
                assertEquals(DESKTOP, Files.readString(note))
                assertEquals(receipt, restarted().apply("ship"))
                assertEquals(1, runs())
                assertEquals(PUBLISHED, revisions())
            }
        }

    @Test
    fun aNoteRemovedMidwayIsNeverRecreated() =
        listOf(BEFORE, AFTER).forEach { step ->
            listOf(DELETE, MOVE).forEach { writer ->
                Race().run {
                    val outcome = racing(step, { runCatching { applications.apply("ship") } }) { writer(note) }
                    assertSettled(TASKS, TICKED)
                    assertFalse(Files.exists(note))
                    assertEquals(step == AFTER, outcome.isSuccess)
                    if (step == BEFORE) assertIs<NotFoundException>(outcome.exceptionOrNull())
                    assertEquals(outcome.getOrNull(), runCatching { restarted().apply("ship") }.getOrNull())
                    assertEquals(if (step == AFTER) PUBLISHED else emptyList(), revisions())
                }
            }
        }

    @Test
    fun anOpenDescriptorKeepsItsLaterWrites() =
        Race().run {
            Files.newOutputStream(note, WRITE).use { descriptor ->
                racing(AFTER, { applications.apply("ship") }) { descriptor.write(DESKTOP.encodeToByteArray()) }
                assertEquals(DESKTOP, texts("SELECT proposed FROM conflicts").single())
                descriptor.write("later\n".encodeToByteArray())
            }
            assertSettled(DESKTOP, DESKTOP + "later\n")
        }

    @Test
    fun aStagedCandidateIsAbandonedAndRetried() =
        Race().run {
            val attempt = attempt(TICKED).also(::stage)
            assertSettled(TASKS, TICKED)
            assertEquals(PublicationState.ABANDONED, state(attempt))
            assertEquals(TASKS, Files.readString(note))
            assertEquals(
                ProposalState.APPLIED,
                restarted()
                    .apply("ship")
                    .proposals
                    .single()
                    .state,
            )
            assertEquals(TICKED, Files.readString(note))
            assertEquals(PUBLISHED, revisions())
        }

    @Test
    fun aCrashBeforeTheReviewIsRecordedStillHoldsTheOtherEdit() =
        Race("ship", "test").run {
            val desktop = TASKS.replace("test", "verify")
            val candidate = desktop.replace("[ ] ship", "[x] ship")
            Files.writeString(note, desktop)
            val attempt = attempt(candidate, expected = desktop)
            publish(attempt)
            assertSettled(desktop, candidate)
            val receipt = restarted().apply("all")
            assertEquals(listOf(ProposalState.APPLIED, ProposalState.CONFLICT), receipt.proposals.map { it.state })
            assertEquals(candidate, Files.readString(note))
            assertEquals(receipt, restarted().apply("all"))
            assertEquals(listOf("$desktop[]", "$candidate[\"ship\"]"), revisions())
        }

    @Test
    fun undoingAPublishedEditSurvivesTheNextOne() =
        Race("ship", "test").run {
            val first = applications.apply("ship")
            Files.writeString(note, TASKS)
            applications.apply("test")
            assertEquals(TASKS.replace("[ ] test", "[x] test"), Files.readString(note))
            assertEquals(first, restarted().apply("ship"))
            val retested = TASKS.replace("[ ] test", "[x] test")
            assertEquals(PUBLISHED + listOf("$TASKS[]", "$retested[\"test\"]"), revisions())
        }

    @Test
    fun repeatedSubmissionsExchangeOnce() =
        Race().run {
            val receipts = racing(BEFORE, { List(8) { async { applications.apply("ship") } }.map { it.finished() } }) {}
            assertEquals(1, receipts.distinct().size)
            assertEquals(PUBLISHED, revisions())
            assertEquals(1, runs())
        }

    @Test
    fun repeatedListsExchangeOnce() =
        Race("ship", "test").run {
            val list = ApplyRequest("list", "Tasks.md", listOf("ship", "test"))
            val receipts = racing(BEFORE, { List(8) { async { applications.apply(list) } }.map { it.finished() } }) {}
            assertEquals(1, receipts.distinct().size)
            assertEquals(listOf(ProposalState.APPLIED, ProposalState.APPLIED), receipts.first().proposals.map { it.state })
            assertEquals(listOf("$TASKS[]", TICKED.replace("[ ] test", "[x] test") + "[\"ship\",\"test\"]"), revisions())
            assertEquals(1, runs())
        }

    @Test
    fun competingResolutionsKeepOneDecision() =
        Race("test").run {
            val conflict = disputed()
            val decisions = listOf(ResolutionChoice.APPLY_MINE, ResolutionChoice.KEEP_CURRENT).map { decision(it) }
            val outcomes = decisions.map { async { runCatching { applications.resolve(conflict, it) } } }.map { it.finished() }
            assertIs<ConflictException>(outcomes.single { it.isFailure }.exceptionOrNull())
            val winner = outcomes.indexOfFirst { it.isSuccess }
            assertEquals(outcomes[winner].getOrThrow(), restarted().resolve(conflict, decisions[winner]))
            assertEquals(winner == 0, "[x] test" in Files.readString(note))
        }

    @Test
    fun aStagedResolutionCanRetry() =
        Race("test").run {
            val conflict = disputed()
            val live = Files.readString(note)
            val decision = decision(ResolutionChoice.APPLY_MINE)
            stage(attempt(TICKED, live, "test", StoredResolution(conflict, decision)))
            assertSettled(live)
            assertEquals(live, Files.readString(note))
            val receipt = restarted().resolve(conflict, decision)
            assertEquals(ProposalState.APPLIED, receipt.proposals.single().state)
            assertEquals(receipt, restarted().resolve(conflict, decision))
        }

    @Test
    fun anEditDuringAResolutionOpensAnotherReview() =
        Race("test").run {
            val conflict = disputed()
            val decision = decision(ResolutionChoice.APPLY_MINE)
            val receipt = racing(BEFORE, { applications.resolve(conflict, decision) }) { IN_PLACE(note) }
            val live = TASKS.replace("test", "verify")
            assertSettled(live, DESKTOP)
            val resolved = live.replace("[ ] verify", "[x] test")
            assertEquals(listOf("$live[]", "$DESKTOP[]", "$resolved[\"test\"]"), revisions())
            assertEquals(listOf(DESKTOP), texts("SELECT proposed FROM conflicts WHERE state = 'open'"))
            assertEquals(receipt, restarted().resolve(conflict, decision))
        }

    @Test
    fun aConflictWaitsForItsMovedNote() =
        Race("test").run {
            val conflict = disputed()
            val live = Files.readString(note)
            MOVE(note)
            assertFailsWith<NotFoundException> { restarted().compare(conflict) }
            assertSettled(TASKS, live)
            assertFalse(Files.exists(note))
            Files.move(note.resolveSibling("Moved.md"), note)
            restarted().resolve(conflict, decision(ResolutionChoice.APPLY_MINE))
            assertTrue("[x] test" in Files.readString(note))
        }

    @Test
    fun anUnreadableSlotNeverBlocksAnotherNote() =
        Race().run {
            val blocked = attempt(TICKED)
            stage(blocked)
            Files.delete(slot(blocked))
            Files.createSymbolicLink(slot(blocked), note)
            insert("Other.md", "other")
            val other = attempt(TICKED, edit = "other", path = "Other.md")
            runCatching { restarted().recover() }
            assertEquals(PublicationState.ABANDONED, state(other))
        }

    @Test
    fun recoveryToleratesAnApplicationInProgress() =
        Race().run {
            val failure = CompletableFuture<Throwable?>()
            racing(BEFORE, { applications.apply("ship") }) {
                val recovery = Thread { failure.complete(runCatching { applications.recover() }.exceptionOrNull()) }
                recovery.start()
                recovery.awaitLock()
            }
            assertEquals(null, failure.finished())
        }

    @Test
    fun anOrphanedHelperNeverLandsAfterRecovery() =
        Race().run {
            val attempt = attempt(TICKED)
            val desktop = TICKED + "- [ ] review\n"
            racing(BEFORE, { publish(attempt) }) {
                restarted().recover()
                restarted().apply("ship")
                Files.writeString(note, desktop)
            }
            assertSettled(desktop)
            assertEquals(desktop, Files.readString(note))
            assertEquals(PublicationState.ABANDONED, state(attempt))
        }

    @Test
    fun aLinkedNoteNeverBlocksAnotherNote() =
        Race().run {
            insert("Other.md", "other")
            val id = UUID.randomUUID().toString()
            conflicts.open(StoredConflict(id, "Other.md", "Other.md", TASKS, TICKED, DESKTOP))
            Files.move(root.resolve("Other.md"), root.resolve("Real.md"))
            Files.createSymbolicLink(root.resolve("Other.md"), root.resolve("Real.md"))
            assertEquals(
                ProposalState.APPLIED,
                applications
                    .apply("ship")
                    .proposals
                    .single()
                    .state,
            )
            assertEquals(1, conflicts.unexported().size)
        }

    private companion object {
        const val TASKS = "- [ ] ship\n- [ ] test\n- [ ] deploy\n"
        const val TICKED = "- [x] ship\n- [ ] test\n- [ ] deploy\n"
        const val DESKTOP = "- [ ] sail\n- [ ] test\n- [ ] deploy\n- [ ] desktop\n"
        val PUBLISHED = listOf("$TASKS[]", "$TICKED[\"ship\"]")
        const val STAGE = ".write-recovery"
        const val BEFORE = "before"
        const val AFTER = "after"

        val THREADS: Executor = Executor { Thread(it).apply { isDaemon = true }.start() }
        val IN_PLACE = { note: Path -> Files.writeString(note, DESKTOP).let {} }
        val SAVE_BY_RENAME = { note: Path ->
            Files.move(Files.writeString(note.resolveSibling("saving"), DESKTOP), note, ATOMIC_MOVE).let {}
        }
        val DELETE = { note: Path -> Files.delete(note) }
        val MOVE = { note: Path -> Files.move(note, note.resolveSibling("Moved.md")).let {} }

        fun <T> async(work: () -> T): CompletableFuture<T> = CompletableFuture.supplyAsync(work, THREADS)

        fun <T> CompletableFuture<T>.finished(): T = get(30, TimeUnit.SECONDS)

        /** Returns once the thread waits for a note lock. */
        fun Thread.awaitLock() =
            async {
                while (state != Thread.State.BLOCKED || "JournalService" !in stackTrace.first().className) Thread.onSpinWait()
            }.finished()
    }

    /** The services one server run shares. */
    private class Services(
        files: FileService,
        database: Database,
        exchange: PublicationService,
    ) {
        private val conversions = ConversionRepository(database)
        private val publications = PublicationRepository(database)
        private val conflicts = ConflictRepository(database)
        private val journal = JournalService(files, conversions, publications, conflicts, exchange)
        private val applications = ApplicationService(files, conversions, publications, conflicts, journal)
        private val resolver = ConflictService(files, conversions, publications, conflicts, journal)

        fun apply(id: String) = applications.apply(id)

        fun apply(request: ApplyRequest) = applications.apply(request)

        fun resolve(
            id: String,
            resolution: ConflictResolution,
        ) = resolver.resolve(id, resolution)

        fun compare(id: String) = resolver.compare(id)

        fun recover() = journal.recover()
    }

    /** One vault whose helper pauses once on the armed side of an exchange. */
    private class Race(
        vararg edits: String = arrayOf("ship"),
    ) {
        val root = VaultFactory.create().also { Files.writeString(it.resolve("Tasks.md"), TASKS) }
        val note: Path = root.resolve("Tasks.md")
        private val vault = VaultFactory.properties(root)
        private val files = FileService(vault)
        private val directory = Files.createTempDirectory("races")
        private val helper = directory.resolve("helper.sh")
        private val database = openDatabase(directory)
        private val publications = PublicationRepository(database)
        val repository = ConversionRepository(database)
        val conflicts = ConflictRepository(database)
        val applications = restarted()

        init {
            val fifos = listOf(BEFORE, AFTER).flatMap { listOf("$it-ready", "$it-go") }
            check(ProcessBuilder(listOf("mkfifo") + fifos).directory(directory.toFile()).start().waitFor() == 0)
            Files.writeString(
                helper,
                """
                #!/bin/sh
                pause() { rm "$directory/$1" 2> /dev/null && echo > "$directory/$1-ready" && read -r _ < "$directory/$1-go"; }
                [ $# -eq 3 ] && echo >> "$directory/runs" && pause before
                "${System.getProperty("publicationHelper")}" "$@"
                code=$?
                [ $# -eq 3 ] && pause after
                exit ${'$'}code
                """.trimIndent(),
            )
            Files.setPosixFilePermissions(helper, PosixFilePermissions.fromString("rwx------"))
            insert("Tasks.md", *edits)
        }

        /** A new service on the same journal and vault. */
        fun restarted() = Services(files, openDatabase(directory), publisher())

        fun runs(): Int =
            directory
                .resolve("runs")
                .takeIf(Files::exists)
                ?.let(Files::readAllLines)
                ?.size ?: 0

        /** Runs [work] and calls [writer] while its exchange is paused. */
        fun <T> racing(
            step: String,
            work: () -> T,
            writer: () -> Unit,
        ): T {
            Files.createFile(directory.resolve(step))
            val working = async(work)
            async { Files.readString(directory.resolve("$step-ready")) }.finished()
            writer()
            async { Files.writeString(directory.resolve("$step-go"), "go\n", WRITE) }.finished()
            return working.finished()
        }

        /** Restarts, then checks nothing was written and every version survives. */
        fun assertSettled(vararg versions: String = arrayOf(TASKS, DESKTOP, TICKED)) {
            val before = runs()
            val live = note.takeIf(Files::exists)?.let(Files::readString)
            restarted().recover()
            assertEquals(before, runs())
            assertEquals(live, note.takeIf(Files::exists)?.let(Files::readString))
            val settled = revisions()
            restarted().recover()
            assertEquals(settled, revisions())
            val stored = Files.walk(root).use { paths -> paths.filter(Files::isRegularFile).toList() }.map(Files::readString)
            val recorded =
                listOf("SELECT expected FROM publications", "SELECT candidate FROM publications") +
                    listOf("base", "proposed", "observed").map { "SELECT $it FROM conflicts" }
            assertEquals(emptyList(), versions.toList() - (stored + recorded.flatMap(::texts)).toSet())
        }

        fun texts(query: String): List<String> =
            DriverManager.getConnection("jdbc:sqlite:${directory.resolve("knowledge.db")}").use { connection ->
                val rows = connection.createStatement().executeQuery(query)
                generateSequence { if (rows.next()) rows.getString(1) else null }.toList()
            }

        /** Each source revision in order, followed by its proposal IDs. */
        fun revisions() =
            texts("SELECT source || applied_proposal_ids FROM source_revisions NATURAL JOIN note_sources ORDER BY revision_id")

        fun attempt(
            candidate: String,
            expected: String = TASKS,
            edit: String = "ship",
            resolution: StoredResolution? = null,
            path: String = "Tasks.md",
        ) = StoredPublication(UUID.randomUUID().toString(), path, path, expected, candidate, listOf(SelectedEdit(edit, edit))).also {
            publications.transaction {
                publications.prepare(it)
                resolution?.let { decided -> conflicts.recordResolution(decided.copy(publicationId = it.publicationId)) }
            }
        }

        fun publish(attempt: StoredPublication) =
            with(attempt) { publisher().publish(notePath, publicationId, expected.encodeToByteArray(), candidate.encodeToByteArray()) }

        fun slot(attempt: StoredPublication): Path = root.resolve(STAGE).resolve(attempt.publicationId)

        /** The state a crash leaves between staging and the exchange. */
        fun stage(attempt: StoredPublication) {
            Files.createDirectories(root.resolve(STAGE), PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------")))
            Files.writeString(slot(attempt), attempt.candidate)
        }

        fun state(attempt: StoredPublication) = publications.publication(attempt.publicationId)?.state

        /** A desktop rename of the `test` task disputes its tick. */
        fun disputed(): String {
            Files.writeString(note, TASKS.replace("test", "verify"))
            return checkNotNull(
                applications
                    .apply("test")
                    .proposals
                    .single()
                    .conflictId,
            )
        }

        fun decision(choice: ResolutionChoice) = ConflictResolution(choice.name, files.version("Tasks.md").hash, choice)

        /** Queues recognised ticks under a job named after [path]. */
        fun insert(
            path: String,
            vararg edits: String,
        ) {
            Files.writeString(root.resolve(path), TASKS)
            val hash = files.version(path).hash
            val proposals =
                edits.map {
                    val box = TASKS.indexOf("[ ] ${if (it == "other") "ship" else it}")
                    Proposal(it, hash, listOf("$it-stroke"), listOf(Splice(box, box + 3, "[x]")), hash, emptyList())
                }
            val frame = CaptureFrame(ContentRect(0.0, 0.0, 1.0, 1.0), 1.0, PngImage("ink"), PngImage("page"))
            val group = InkGroup("ink", 1, emptyList(), emptyList(), frame)
            val outcome = Recognised(if (path == "Tasks.md") "all" else path, proposals, emptyList())
            repository.transaction { insert(path, ConversionRequest(path, path, hash, listOf(group)), listOf(outcome), TASKS) }
        }

        private fun publisher() = PublicationService(files, vault, helper.toString())
    }
}
