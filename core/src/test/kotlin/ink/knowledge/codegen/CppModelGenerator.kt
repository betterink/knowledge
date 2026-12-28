package ink.knowledge.codegen

import ink.knowledge.models.ApiJson
import kotlinx.serialization.ExperimentalSerializationApi
import kotlinx.serialization.KSerializer
import kotlinx.serialization.descriptors.PolymorphicKind
import kotlinx.serialization.descriptors.PrimitiveKind
import kotlinx.serialization.descriptors.SerialDescriptor
import kotlinx.serialization.descriptors.SerialKind
import kotlinx.serialization.descriptors.StructureKind
import kotlinx.serialization.descriptors.elementDescriptors
import kotlinx.serialization.descriptors.nonNullOriginal
import java.nio.file.Files
import java.nio.file.Path

const val HEADER = "ApiModels.h"
const val SOURCE = "ApiModels.cpp"

/** Writes the generated C++ models into the directory given as the only argument. */
fun main(args: Array<String>) {
    val directory = Path.of(args.single())
    CppModelGenerator(clientRoots, requestRoots).files().forEach { (name, text) -> Files.writeString(directory.resolve(name), text) }
}

@OptIn(ExperimentalSerializationApi::class)
class CppModelGenerator(
    responseRoots: List<KSerializer<*>>,
    private val requestRoots: List<KSerializer<*>>,
) {
    private val roots = responseRoots + requestRoots
    private val discriminator = ApiJson.configuration.classDiscriminator
    private val types = LinkedHashMap<String, SerialDescriptor>()
    private val rootNames = roots.map { cppType(it.descriptor) }

    private val requestTypes = LinkedHashMap<String, SerialDescriptor>()

    init {
        roots.forEach { collect(it.descriptor, types) }
        requestRoots.forEach { collect(it.descriptor, requestTypes) }
    }

    fun files(): Map<String, String> = mapOf(HEADER to header(), SOURCE to source())

    private fun collect(
        descriptor: SerialDescriptor,
        collected: MutableMap<String, SerialDescriptor>,
    ) {
        val type = descriptor.nonNullOriginal
        when (type.kind) {
            is PrimitiveKind -> return
            StructureKind.LIST, StructureKind.MAP -> type.elementDescriptors.forEach { collect(it, collected) }
            StructureKind.CLASS, StructureKind.OBJECT, SerialKind.ENUM, PolymorphicKind.SEALED -> {
                val name = typeName(type)
                val known = collected[name]
                if (known != null) {
                    check(known.serialName == type.serialName) { "Two types map to C++ name $name" }
                    return
                }
                collected[name] = type
                when (type.kind) {
                    StructureKind.CLASS -> type.elementDescriptors.forEach { collect(it, collected) }
                    PolymorphicKind.SEALED -> subtypes(type).forEach { collect(it, collected) }
                    else -> Unit
                }
            }
            else -> error("Unsupported serial kind ${type.kind} in ${type.serialName}")
        }
    }

    private fun typeName(descriptor: SerialDescriptor) =
        descriptor.nonNullOriginal.serialName
            .substringAfterLast('.')
            .split('_')
            .joinToString("") { part -> part.replaceFirstChar { it.uppercase() } }

    private fun subtypes(sealed: SerialDescriptor) = sealed.getElementDescriptor(1).elementDescriptors.toList()

    /** A class, or a field-less `data object` kind. */
    private fun isStruct(descriptor: SerialDescriptor) = descriptor.kind == StructureKind.CLASS || descriptor.kind == StructureKind.OBJECT

    private fun cppType(descriptor: SerialDescriptor): String {
        val type = descriptor.nonNullOriginal
        val base =
            when (type.kind) {
                PrimitiveKind.STRING -> "QString"
                PrimitiveKind.INT -> "int"
                PrimitiveKind.LONG -> "qint64"
                PrimitiveKind.BOOLEAN -> "bool"
                PrimitiveKind.DOUBLE, PrimitiveKind.FLOAT -> "double"
                StructureKind.LIST -> "std::vector<${cppType(type.getElementDescriptor(0))}>"
                StructureKind.MAP -> {
                    check(type.getElementDescriptor(0).kind == PrimitiveKind.STRING) { "Map keys must be strings in ${type.serialName}" }
                    "std::map<QString, ${cppType(type.getElementDescriptor(1))}>"
                }
                StructureKind.CLASS, StructureKind.OBJECT, SerialKind.ENUM, PolymorphicKind.SEALED -> typeName(type)
                else -> error("Unsupported serial kind ${type.kind} in ${type.serialName}")
            }
        return if (descriptor.isNullable) "std::optional<$base>" else base
    }

    /** Types a declaration needs complete: direct and optional members, not containers. */
    private fun completeDependencies(descriptor: SerialDescriptor): List<String> {
        val type = descriptor.nonNullOriginal
        return when (type.kind) {
            StructureKind.CLASS, StructureKind.OBJECT -> if (typeName(type) in types) listOf(typeName(type)) else emptyList()
            PolymorphicKind.SEALED -> subtypes(type).map(::typeName)
            else -> emptyList()
        }
    }

    private fun structOrder(): List<SerialDescriptor> {
        val ordered = LinkedHashMap<String, SerialDescriptor>()
        val visiting = mutableSetOf<String>()

        fun visit(type: SerialDescriptor) {
            val name = typeName(type)
            if (name in ordered) return
            check(visiting.add(name)) { "$name contains itself without a list or map" }
            type.elementDescriptors
                .flatMap(::completeDependencies)
                .forEach { visit(types.getValue(it)) }
            ordered[name] = type
        }
        types.values.filter(::isStruct).forEach(::visit)
        return ordered.values.toList()
    }

    private fun header() =
        buildString {
            appendLine("// Generated from core's serializers by `./gradlew generateClientModels`. Do not edit.")
            appendLine("#pragma once")
            appendLine("#include <QtCore/QByteArray>")
            appendLine("#include <QtCore/QString>")
            appendLine("#include <map>")
            appendLine("#include <optional>")
            appendLine("#include <variant>")
            appendLine("#include <vector>")
            appendLine()
            appendLine("namespace api {")
            types.values.filter { it.kind == SerialKind.ENUM }.forEach { enum ->
                appendLine("enum class ${typeName(enum)} { ${(0 until enum.elementsCount).joinToString { enum.getElementName(it) }} };")
            }
            types.values.filter(::isStruct).forEach { appendLine("struct ${typeName(it)};") }
            types.values.filter { it.kind == PolymorphicKind.SEALED }.forEach { sealed ->
                appendLine("// Selected by the \"$discriminator\" field.")
                appendLine("using ${typeName(sealed)} = std::variant<${subtypes(sealed).joinToString { typeName(it) }}>;")
            }
            structOrder().forEach { struct ->
                appendLine()
                appendLine("struct ${typeName(struct)} {")
                (0 until struct.elementsCount).forEach { i ->
                    appendLine("    ${cppType(struct.getElementDescriptor(i))} ${struct.getElementName(i)}{};")
                }
                appendLine("};")
            }
            appendLine()
            requestRoots.forEach { appendLine("QByteArray encode(const ${cppType(it.descriptor)} &request);") }
            appendLine("// Returns nullopt on invalid JSON and sets error to \"<path>: <reason>\".")
            appendLine("template <typename T> std::optional<T> parse(const QByteArray &json, QString *error = nullptr);")
            rootNames.forEach { appendLine("extern template std::optional<$it> parse<$it>(const QByteArray &, QString *);") }
            appendLine("}")
        }

    private fun source() =
        buildString {
            appendLine("// Generated from core's serializers by `./gradlew generateClientModels`. Do not edit.")
            appendLine("#include \"$HEADER\"")
            append(PRELUDE)
            appendLine()
            types.keys.forEach { appendLine("bool read(Reader &, const QJsonValue &, $it &);") }
            append(CONTAINERS)
            types.values.forEach { type ->
                appendLine()
                when (type.kind) {
                    SerialKind.ENUM -> enumReader(type)
                    PolymorphicKind.SEALED -> sealedReader(type)
                    else -> structReader(type)
                }
            }
            requestWriters()
            appendLine("} // namespace")
            requestRoots.forEach {
                appendLine("QByteArray encode(const ${cppType(it.descriptor)} &request) {")
                appendLine("    return QJsonDocument(write(request).toObject()).toJson(QJsonDocument::Compact);")
                appendLine("}")
            }
            append(ENTRY)
            rootNames.forEach { appendLine("template std::optional<$it> parse<$it>(const QByteArray &, QString *);") }
            appendLine("}")
        }

    private fun StringBuilder.requestWriters() {
        val variants = requestTypes.values.filter { it.kind == PolymorphicKind.SEALED }.flatMap(::subtypes)
        requestTypes.keys.forEach { appendLine("QJsonValue write(const $it &);") }
        appendLine("QJsonValue write(const QString &value) { return value; }")
        appendLine("QJsonObject write(const std::map<QString, QString> &values) {")
        appendLine("    QJsonObject object;")
        appendLine("    for (const auto &[key, value] : values) object.insert(key, value);")
        appendLine("    return object;")
        appendLine("}")
        appendLine("template <typename T> QJsonValue write(const std::optional<T> &value) {")
        appendLine("    return value ? write(*value) : QJsonValue(QJsonValue::Null);")
        appendLine("}")
        appendLine("template <typename T> QJsonArray write(const std::vector<T> &values) {")
        appendLine("    QJsonArray array;")
        appendLine("    for (const auto &value : values) array.append(write(value));")
        appendLine("    return array;")
        appendLine("}")
        requestTypes.forEach { (name, type) ->
            appendLine("QJsonValue write(const $name &value) {")
            when (type.kind) {
                PolymorphicKind.SEALED -> appendLine("    return std::visit([](const auto &item) { return write(item); }, value);")
                SerialKind.ENUM -> {
                    appendLine("    switch (value) {")
                    (0 until type.elementsCount).forEach { i ->
                        val entry = type.getElementName(i)
                        appendLine("    case $name::$entry: return QStringLiteral(\"$entry\");")
                    }
                    appendLine("    }")
                    appendLine("    Q_UNREACHABLE();")
                }
                else -> {
                    appendLine("    return QJsonObject{")
                    if (type in variants) appendLine("        {\"$discriminator\", \"${type.serialName}\"},")
                    (0 until type.elementsCount).forEach { i ->
                        val field = type.getElementName(i)
                        val member = type.getElementDescriptor(i)
                        val value =
                            when {
                                member.kind !is PrimitiveKind -> "write(value.$field)"
                                member.isNullable -> "value.$field ? QJsonValue(*value.$field) : QJsonValue(QJsonValue::Null)"
                                else -> "value.$field"
                            }
                        appendLine("        {\"$field\", $value},")
                    }
                    appendLine("    };")
                }
            }
            appendLine("}")
        }
    }

    private fun StringBuilder.enumReader(enum: SerialDescriptor) {
        val name = typeName(enum)
        appendLine("bool read(Reader &r, const QJsonValue &json, $name &out) {")
        appendLine("    static const std::map<QString, $name> values{")
        (0 until enum.elementsCount).forEach { i ->
            val value = enum.getElementName(i)
            appendLine("        {\"$value\", $name::$value},")
        }
        appendLine("    };")
        appendLine("    return lookup(r, json, values, out);")
        appendLine("}")
    }

    private fun StringBuilder.sealedReader(sealed: SerialDescriptor) {
        val name = typeName(sealed)
        appendLine("bool read(Reader &r, const QJsonValue &json, $name &out) {")
        appendLine("    using Read = bool (*)(Reader &, const QJsonValue &, $name &);")
        appendLine("    static const std::map<QString, Read> kinds{")
        subtypes(sealed).forEach {
            appendLine(
                "        {\"${it.serialName}\", [](Reader &r, const QJsonValue &json, $name &out) { return readAs<${typeName(
                    it,
                )}>(r, json, out); }},",
            )
        }
        appendLine("    };")
        appendLine("    if (!json.isObject()) return r.fail(\"expected object\");")
        appendLine("    Read reader = nullptr;")
        appendLine("    r.path.append(\".$discriminator\");")
        appendLine("    if (!lookup(r, json.toObject().value(\"$discriminator\"), kinds, reader)) return false;")
        appendLine("    r.path.removeLast();")
        appendLine("    return reader(r, json, out);")
        appendLine("}")
    }

    private fun StringBuilder.structReader(struct: SerialDescriptor) {
        if (struct.elementsCount == 0) {
            appendLine("bool read(Reader &r, const QJsonValue &json, ${typeName(struct)} &) {")
            appendLine("    return json.isObject() || r.fail(\"expected object\");")
            appendLine("}")
            return
        }
        appendLine("bool read(Reader &r, const QJsonValue &json, ${typeName(struct)} &out) {")
        appendLine("    if (!json.isObject()) return r.fail(\"expected object\");")
        appendLine("    const QJsonObject object = json.toObject();")
        val fields =
            (0 until struct.elementsCount).map {
                val container = struct.getElementDescriptor(it).kind in setOf(StructureKind.LIST, StructureKind.MAP)
                val reader = if (container && struct.isElementOptional(it)) "collection" else "field"
                "$reader(r, object, \"${struct.getElementName(it)}\", out.${struct.getElementName(it)})"
            }
        appendLine("    return ${fields.joinToString("\n        && ").ifEmpty { "true" }};")
        appendLine("}")
    }
}
