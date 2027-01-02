package ink.knowledge.repository.conversion

import ink.knowledge.enums.conversion.RecordedState
import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.GroupOutcome
import ink.knowledge.models.conversion.Queued
import ink.knowledge.models.conversion.QueuedJob
import ink.knowledge.models.conversion.StoredApplication
import ink.knowledge.models.conversion.StoredGroup
import ink.knowledge.models.conversion.StoredJob
import ink.knowledge.models.conversion.StoredTarget
import ink.knowledge.repository.vault.NoteSources
import ink.knowledge.repository.vault.SourceRevisions
import ink.knowledge.util.conversion.application.applicationIds
import org.jetbrains.exposed.v1.core.Expression
import org.jetbrains.exposed.v1.core.JoinType
import org.jetbrains.exposed.v1.core.Op
import org.jetbrains.exposed.v1.core.QueryBuilder
import org.jetbrains.exposed.v1.core.ResultRow
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.alias
import org.jetbrains.exposed.v1.core.and
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.core.inList
import org.jetbrains.exposed.v1.core.max
import org.jetbrains.exposed.v1.core.stringLiteral
import org.jetbrains.exposed.v1.core.wrapAsExpression
import org.jetbrains.exposed.v1.jdbc.Database
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.update
import org.jetbrains.exposed.v1.jdbc.transactions.transaction as exposedTransaction

class ConversionRepository(
    private val database: Database,
) {
    fun <T> transaction(block: Tx.() -> T): T = exposedTransaction(database) { ExposedTx.block() }

    interface Tx {
        fun jobByRequestId(requestId: String): StoredJob?

        fun jobById(jobId: String): StoredJob?

        fun latestRevision(
            notePath: String,
            groupId: String,
        ): Long?

        fun insert(
            jobId: String,
            request: ConversionRequest,
            outcomes: List<GroupOutcome>,
            source: String,
        ): StoredJob

        /** The oldest job's queued groups that are still their latest revision. */
        fun nextQueued(): QueuedJob?

        /** Outcomes of every request that captured [notePath] as [source]. */
        fun outcomes(
            notePath: String,
            source: String,
        ): List<GroupOutcome>

        /** Records [outcome] only while the group is queued and latest; true when recorded. */
        fun record(
            jobId: String,
            position: Int,
            outcome: GroupOutcome,
        ): Boolean

        /** The job holding the recognition, edit or proposal [id]. */
        fun target(id: String): StoredTarget? = targets(listOf(id))[id]

        /** The jobs holding [ids]; an unknown ID has no entry. */
        fun targets(ids: List<String>): Map<String, StoredTarget>

        /** Proposals published since [target] was captured, in landing order. */
        fun publishedSince(target: StoredTarget): List<Pair<String, StoredTarget>>
    }

    private object ExposedTx : Tx {
        override fun jobByRequestId(requestId: String) = job { ConversionJobs.requestId eq requestId }

        override fun jobById(jobId: String) = job { ConversionJobs.jobId eq jobId }

        override fun latestRevision(
            notePath: String,
            groupId: String,
        ): Long? =
            ConversionGroups.revision.max().let { max ->
                ConversionGroups
                    .select(max)
                    .where { (ConversionGroups.notePath eq notePath) and (ConversionGroups.groupId eq groupId) }
                    .single()[max]
            }

        override fun insert(
            jobId: String,
            request: ConversionRequest,
            outcomes: List<GroupOutcome>,
            source: String,
        ): StoredJob {
            NoteSources.retain(request.notePath, request.baseSourceHash, source)
            ConversionJobs.insert {
                it[ConversionJobs.jobId] = jobId
                it[requestId] = request.requestId
                it[ConversionJobs.request] = ApiJson.encodeToString(request)
                it[ConversionJobs.noteSource] = source
            }
            request.actions.zip(outcomes).forEachIndexed { position, (action, outcome) ->
                ConversionGroups.insert {
                    it[ConversionGroups.jobId] = jobId
                    it[ConversionGroups.position] = position
                    it[notePath] = request.notePath
                    it[groupId] = action.groupId
                    it[revision] = action.revision
                    it[ConversionGroups.outcome] = ApiJson.encodeToString<GroupOutcome>(outcome)
                }
                indexTargets(jobId, position, outcome)
            }
            return StoredJob(jobId, request, groups(jobId))
        }

        override fun nextQueued(): QueuedJob? =
            (ConversionGroups innerJoin ConversionJobs)
                .select(ConversionJobs.jobId, ConversionJobs.request, ConversionJobs.noteSource)
                .where { queuedLatest() }
                .orderBy(JobOrder)
                .limit(1)
                .singleOrNull()
                ?.let {
                    QueuedJob(
                        it[ConversionJobs.jobId],
                        queuedPositions(it[ConversionJobs.jobId]),
                        ApiJson.decodeFromString(it[ConversionJobs.request]),
                        it[ConversionJobs.noteSource],
                    )
                }

        override fun outcomes(
            notePath: String,
            source: String,
        ): List<GroupOutcome> =
            (ConversionGroups innerJoin ConversionJobs)
                .select(ConversionGroups.outcome)
                .where { (ConversionGroups.notePath eq notePath) and (ConversionJobs.noteSource eq source) }
                .map { ApiJson.decodeFromString(it[ConversionGroups.outcome]) }

        override fun record(
            jobId: String,
            position: Int,
            outcome: GroupOutcome,
        ): Boolean =
            (
                ConversionGroups.update(
                    where = { (ConversionGroups.jobId eq jobId) and (ConversionGroups.position eq position) and queuedLatest() },
                ) { it[ConversionGroups.outcome] = ApiJson.encodeToString<GroupOutcome>(outcome) } == 1
            ).also { if (it) indexTargets(jobId, position, outcome) }

        private fun indexTargets(
            jobId: String,
            position: Int,
            outcome: GroupOutcome,
        ) = outcome.applicationIds.forEach { id ->
            ApplicationTargets.insert(
                ConversionGroups
                    .select(stringLiteral(id), ConversionGroups.jobId, ConversionGroups.groupId)
                    .where { (ConversionGroups.jobId eq jobId) and (ConversionGroups.position eq position) },
            )
        }

        override fun targets(ids: List<String>): Map<String, StoredTarget> {
            val rows = targetRows(ids)
            val jobIds = rows.map { it[ApplicationTargets.jobId] }.distinct()
            val groups = jobIds.associateWith(::groups)
            val applications = jobIds.associateWith(::applications)
            return rows.associate {
                val jobId = it[ApplicationTargets.jobId]
                it[ApplicationTargets.targetId] to
                    StoredTarget(
                        jobId,
                        it[ApplicationTargets.groupId],
                        it[ConversionGroups.notePath],
                        checkNotNull(it[ConversionJobs.noteSource]),
                        groups.getValue(jobId),
                        applications.getValue(jobId),
                    )
            }
        }

        override fun publishedSince(target: StoredTarget): List<Pair<String, StoredTarget>> {
            val ids = SourceRevisions.publishedSince(target.notePath, target.source)
            val targets = targets(ids)
            return ids.mapNotNull { id -> targets[id]?.let { id to it } }
        }

        private fun targetRows(ids: List<String>): List<ResultRow> =
            ApplicationTargets
                .join(
                    ConversionGroups,
                    JoinType.INNER,
                    additionalConstraint = {
                        (ConversionGroups.jobId eq ApplicationTargets.jobId) and (ConversionGroups.groupId eq ApplicationTargets.groupId)
                    },
                ).join(ConversionJobs, JoinType.INNER, ApplicationTargets.jobId, ConversionJobs.jobId)
                .select(
                    ApplicationTargets.targetId,
                    ApplicationTargets.jobId,
                    ApplicationTargets.groupId,
                    ConversionGroups.notePath,
                    ConversionJobs.noteSource,
                ).where { ApplicationTargets.targetId inList ids }
                .toList()

        private fun applications(jobId: String): List<StoredApplication> =
            Applications
                .select(Applications.editId, Applications.proposalId, Applications.state)
                .where { Applications.jobId eq jobId }
                .map {
                    StoredApplication(
                        it[Applications.editId],
                        it[Applications.proposalId],
                        RecordedState.valueOf(it[Applications.state].uppercase()),
                    )
                }

        private fun queuedPositions(jobId: String): List<Int> =
            ConversionGroups
                .select(ConversionGroups.position)
                .where { (ConversionGroups.jobId eq jobId) and queuedLatest() }
                .orderBy(ConversionGroups.position)
                .map { it[ConversionGroups.position] }

        private fun job(condition: () -> Op<Boolean>): StoredJob? =
            ConversionJobs
                .select(ConversionJobs.jobId, ConversionJobs.request)
                .where(condition)
                .singleOrNull()
                ?.let {
                    StoredJob(
                        it[ConversionJobs.jobId],
                        ApiJson.decodeFromString<ConversionRequest>(it[ConversionJobs.request]),
                        groups(it[ConversionJobs.jobId]),
                    )
                }

        private fun groups(jobId: String): List<StoredGroup> =
            latestRevision().let { latest ->
                ConversionGroups
                    .select(ConversionGroups.groupId, ConversionGroups.revision, ConversionGroups.outcome, latest)
                    .where { ConversionGroups.jobId eq jobId }
                    .orderBy(ConversionGroups.position)
                    .map {
                        StoredGroup(
                            it[ConversionGroups.groupId],
                            it[ConversionGroups.revision],
                            ApiJson.decodeFromString<GroupOutcome>(it[ConversionGroups.outcome]),
                            checkNotNull(it[latest]),
                        )
                    }
            }

        private fun queuedLatest(): Op<Boolean> = (ConversionGroups.outcome eq QUEUED) and (ConversionGroups.revision eq latestRevision())

        /** The newest revision of the outer row's group. */
        private fun latestRevision(): Expression<Long?> =
            ConversionGroups.alias("latest").let { latest ->
                wrapAsExpression(
                    latest
                        .select(latest[ConversionGroups.revision].max())
                        .where {
                            (latest[ConversionGroups.notePath] eq ConversionGroups.notePath) and
                                (latest[ConversionGroups.groupId] eq ConversionGroups.groupId)
                        },
                )
            }
    }
}

internal object ConversionJobs : Table("conversion_jobs") {
    val jobId = text("job_id")
    val requestId = text("request_id")
    val request = text("request")
    val noteSource = text("source").nullable()

    override val primaryKey = PrimaryKey(jobId)
}

internal object ConversionGroups : Table("conversion_groups") {
    val jobId = text("job_id").references(ConversionJobs.jobId)
    val position = integer("position")
    val notePath = text("note_path")
    val groupId = text("group_id")
    val revision = long("revision")
    val outcome = text("outcome")

    override val primaryKey = PrimaryKey(jobId, groupId)

    init {
        index("conversion_groups_revision", false, notePath, groupId, revision)
    }
}

internal object ApplicationTargets : Table("application_targets") {
    val targetId = text("target_id")
    val jobId = text("job_id")
    val groupId = text("group_id")

    override val primaryKey = PrimaryKey(targetId)

    init {
        foreignKey(jobId to ConversionGroups.jobId, groupId to ConversionGroups.groupId)
    }
}

internal object Applications : Table("applications") {
    val editId = text("edit_id")
    val jobId = text("job_id").references(ConversionJobs.jobId)
    val proposalId = text("proposal_id")
    val state = text("state").check { it inList listOf("applied", "stale") }

    override val primaryKey = PrimaryKey(editId)

    init {
        index("applications_job", false, jobId)
    }
}

/** Insertion order of jobs. */
private object JobOrder : Expression<Long>() {
    override fun toQueryBuilder(queryBuilder: QueryBuilder) {
        queryBuilder.append("conversion_jobs.rowid")
    }
}

private val QUEUED = ApiJson.encodeToString<GroupOutcome>(Queued)
