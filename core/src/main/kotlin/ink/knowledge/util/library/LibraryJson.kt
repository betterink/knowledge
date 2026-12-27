package ink.knowledge.util.library

import ink.knowledge.util.drawing.normalized
import ink.knowledge.util.drawing.string
import kotlinx.serialization.ExperimentalSerializationApi
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonObject

/** [json] as an Excalidraw library, or null without an items array. */
internal fun parseLibrary(json: String): JsonObject? =
    try {
        (Json.parseToJsonElement(json).normalized() as? JsonObject)?.takeIf { it.string("type") == "excalidrawlib" && it.holdsItems() }
    } catch (_: IllegalArgumentException) {
        null
    }

/** Version 1 files keep their items under `library`. */
private fun JsonObject.holdsItems() = get("libraryItems") is JsonArray || get("library") is JsonArray

@OptIn(ExperimentalSerializationApi::class)
private val spaces =
    Json {
        prettyPrint = true
        prettyPrintIndent = "  "
    }

/** This library as the Obsidian plugin lays it out. */
internal fun JsonObject.laidOut(): String = spaces.encodeToString(this)
