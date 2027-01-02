package ink.knowledge.repository.vault

import ink.knowledge.models.ApiJson
import ink.knowledge.models.conversion.OffsetSplice
import ink.knowledge.models.conversion.SourceTransformation
import ink.knowledge.models.conversion.Splice
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.markdown.sourceSplices
import ink.knowledge.util.hash.sha256
import org.jetbrains.exposed.v1.core.SortOrder
import org.jetbrains.exposed.v1.core.Table
import org.jetbrains.exposed.v1.core.eq
import org.jetbrains.exposed.v1.jdbc.insert
import org.jetbrains.exposed.v1.jdbc.select
import org.jetbrains.exposed.v1.jdbc.selectAll

/** Each row is one occurrence of a source; its splices lead from the note's previous row. */
internal object SourceRevisions : Table("source_revisions") {
    val revisionId = long("revision_id").autoIncrement()
    val notePath = text("note_path")
    val sourceHash = text("source_hash")
    val splices = text("splices").nullable()
    val appliedProposalIds = text("applied_proposal_ids")

    override val primaryKey = PrimaryKey(revisionId)

    init {
        foreignKey(notePath to NoteSources.notePath, sourceHash to NoteSources.sourceHash)
        index("source_revisions_note", false, notePath, revisionId)
    }

    /** Appends a change of [notePath]; null [splices] mark a mapping nobody can prove. */
    fun record(
        notePath: String,
        before: String,
        after: String,
        splices: List<Splice>?,
        appliedProposalIds: List<String>,
    ) {
        observe(notePath, before)
        append(notePath, after, splices?.takeIf { applySplices(before, it) == after }, appliedProposalIds)
    }

    /** Appends [source] as an outside change unless it is already the latest revision. */
    fun observe(
        notePath: String,
        source: String,
    ) {
        val latest =
            SourceRevisions
                .select(SourceRevisions.sourceHash)
                .where { SourceRevisions.notePath eq notePath }
                .orderBy(SourceRevisions.revisionId, SortOrder.DESC)
                .limit(1)
                .singleOrNull()
                ?.get(SourceRevisions.sourceHash)
        if (latest == sha256(source.encodeToByteArray())) return
        append(notePath, source, latest?.let { NoteSources.find(notePath, it) }?.let { sourceSplices(it, source) }, emptyList())
    }

    /** Proposals published since [source] was last current, if it ever was. */
    fun publishedSince(
        notePath: String,
        source: String,
    ): List<String> {
        val revisions =
            SourceRevisions
                .select(SourceRevisions.sourceHash, SourceRevisions.appliedProposalIds)
                .where { SourceRevisions.notePath eq notePath }
                .orderBy(SourceRevisions.revisionId)
                .toList()
        val hash = sha256(source.encodeToByteArray())
        val captured = revisions.indexOfLast { it[SourceRevisions.sourceHash] == hash }
        if (captured < 0) return emptyList()
        return revisions.drop(captured + 1).flatMap { ApiJson.decodeFromString<List<String>>(it[SourceRevisions.appliedProposalIds]) }
    }

    /** The proven steps from [origins] to [current]; a repeated hash names no single origin. */
    fun transformations(
        notePath: String,
        origins: Set<String>,
        current: String,
    ): List<SourceTransformation> {
        val revisions =
            SourceRevisions
                .selectAll()
                .where { SourceRevisions.notePath eq notePath }
                .orderBy(SourceRevisions.revisionId)
                .toList()
        val occurrences = revisions.groupingBy { it[SourceRevisions.sourceHash] }.eachCount()
        if (revisions.lastOrNull()?.get(SourceRevisions.sourceHash) != current) return emptyList()
        return revisions
            .zipWithNext { from, to ->
                val hash = from[SourceRevisions.sourceHash]
                to[SourceRevisions.splices]?.takeIf { occurrences[hash] == 1 }?.let {
                    SourceTransformation(
                        hash,
                        to[SourceRevisions.sourceHash],
                        ApiJson.decodeFromString(it),
                        ApiJson.decodeFromString(to[SourceRevisions.appliedProposalIds]),
                    )
                }
            }.takeLastWhile { it != null }
            .filterNotNull()
            .dropWhile { it.fromSourceHash !in origins }
    }

    private fun append(
        path: String,
        source: String,
        splices: List<Splice>?,
        proposalIds: List<String>,
    ) {
        val hash = sha256(source.encodeToByteArray())
        NoteSources.retain(path, hash, source)
        SourceRevisions.insert {
            it[notePath] = path
            it[sourceHash] = hash
            it[SourceRevisions.splices] =
                splices?.map { splice -> OffsetSplice(splice.start, splice.end, splice.text.length) }?.let(ApiJson::encodeToString)
            it[appliedProposalIds] = ApiJson.encodeToString(proposalIds)
        }
    }
}
