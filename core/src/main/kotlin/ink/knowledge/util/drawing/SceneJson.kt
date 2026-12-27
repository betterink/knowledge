package ink.knowledge.util.drawing

import kotlinx.serialization.ExperimentalSerializationApi
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive

/** [json] as an Excalidraw scene, or null without an elements array. */
internal fun parseScene(json: String): JsonObject? =
    try {
        (Json.parseToJsonElement(json).normalized() as? JsonObject)?.takeIf { it["elements"] is JsonArray }
    } catch (_: IllegalArgumentException) {
        null
    }

/** Spells equal numbers alike; the parser also lets bare words through. */
internal fun JsonElement.normalized(): JsonElement =
    when (this) {
        is JsonObject -> JsonObject(mapValues { it.value.normalized() })
        is JsonArray -> JsonArray(map { it.normalized() })
        is JsonPrimitive -> if (isString || content in setOf("null", "true", "false")) this else number(content)
    }

private fun number(literal: String): JsonPrimitive =
    literal.toLongOrNull()?.let(::JsonPrimitive)
        ?: JsonPrimitive(literal.toDouble().also { require(it.isFinite()) })

@OptIn(ExperimentalSerializationApi::class)
private val tabs =
    Json {
        prettyPrint = true
        prettyPrintIndent = "\t"
    }

/** This scene as the plugin lays out an uncompressed one. */
internal fun JsonObject.indented(): String = tabs.encodeToString(this)

/** This scene's elements that are not deleted. */
internal fun JsonObject.shown(): List<JsonObject> =
    (get("elements") as JsonArray).filterIsInstance<JsonObject>().filter { it["isDeleted"] != JsonPrimitive(true) }

/** Those of [type]. */
internal fun JsonObject.shown(type: String): List<JsonObject> = shown().filter { it.string("type") == type }

internal fun JsonObject.string(key: String): String = (get(key) as? JsonPrimitive)?.takeIf { it.isString }?.content.orEmpty()
