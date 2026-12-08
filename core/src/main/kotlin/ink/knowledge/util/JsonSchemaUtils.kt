package ink.knowledge.util

import kotlinx.serialization.descriptors.PrimitiveKind
import kotlinx.serialization.descriptors.SerialDescriptor
import kotlinx.serialization.descriptors.SerialKind
import kotlinx.serialization.descriptors.StructureKind
import kotlinx.serialization.descriptors.elementNames
import kotlinx.serialization.json.JsonObject
import kotlinx.serialization.json.add
import kotlinx.serialization.json.buildJsonObject
import kotlinx.serialization.json.put
import kotlinx.serialization.json.putJsonArray
import kotlinx.serialization.json.putJsonObject

/** JSON Schema for a serializable type, as structured outputs expect. */
object JsonSchemaUtils {
    fun of(descriptor: SerialDescriptor): JsonObject =
        when (descriptor.kind) {
            StructureKind.CLASS ->
                buildJsonObject {
                    put("type", "object")
                    putJsonObject("properties") {
                        repeat(descriptor.elementsCount) {
                            put(descriptor.getElementName(it), of(descriptor.getElementDescriptor(it)))
                        }
                    }
                    putJsonArray("required") { descriptor.elementNames.forEach { add(it) } }
                    put("additionalProperties", false)
                }
            StructureKind.LIST ->
                buildJsonObject {
                    put("type", "array")
                    put("items", of(descriptor.getElementDescriptor(0)))
                }
            SerialKind.ENUM ->
                buildJsonObject {
                    put("type", "string")
                    putJsonArray("enum") { descriptor.elementNames.forEach { add(it) } }
                }
            PrimitiveKind.STRING -> type("string")
            PrimitiveKind.BOOLEAN -> type("boolean")
            PrimitiveKind.INT, PrimitiveKind.LONG -> type("integer")
            PrimitiveKind.FLOAT, PrimitiveKind.DOUBLE -> type("number")
            else -> throw IllegalArgumentException("Structured output cannot describe ${descriptor.serialName} (${descriptor.kind})")
        }

    private fun type(name: String) = buildJsonObject { put("type", name) }
}
