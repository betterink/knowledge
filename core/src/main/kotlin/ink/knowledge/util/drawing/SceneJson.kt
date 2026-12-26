package ink.knowledge.util.drawing

import kotlinx.serialization.SerializationException
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.JsonArray
import kotlinx.serialization.json.JsonElement
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.JsonPrimitive

/** [json] as an Excalidraw scene, or null without an elements array. */
internal fun parseScene(json: String): JsonObject? =
    try {
        (Json.parseToJsonElement(json) as? JsonObject)?.takeIf { it["elements"] is JsonArray && it.hasJsonLiterals() }
    } catch (_: SerializationException) {
        null
    }

/** False for bare words such as NaN, which the parser lets through. */
private fun JsonElement.hasJsonLiterals(): Boolean =
    when (this) {
        is JsonObject -> values.all { it.hasJsonLiterals() }
        is JsonArray -> all { it.hasJsonLiterals() }
        is JsonPrimitive -> isString || content in setOf("null", "true", "false") || content.toBigDecimalOrNull() != null
    }
