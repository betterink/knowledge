package ink.knowledge.models.base

import ink.knowledge.models.page.PropertyValue
import kotlinx.serialization.Serializable

/** One Base embed evaluated against the vault: the rows its host page shows. */
@Serializable
data class Dataview(
    val id: String, // hex SHA-256 of host + "\n" + raw
    val host: String, // embedding page path
    val raw: String, // embed text inside ![[ ]]
    val base: String?, // resolved .base path, null when unresolved
    val view: String?, // evaluated view name, null when no view matched
    val columns: List<String>,
    val rows: List<ViewRow>,
    val resultHash: String,
    val error: String?, // set when the embed cannot be evaluated
)

@Serializable
data class ViewRow(
    val path: String,
    val values: Map<String, PropertyValue>, // column -> value
    val group: PropertyValue?, // groupBy value, null without groupBy
)

/** A `/v1/views` entry: the view id the tablet finds by host page and embed text. */
@Serializable
data class ViewEntry(
    val id: String,
    val host: String,
    val raw: String,
    val hash: String,
)
