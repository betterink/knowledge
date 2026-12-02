package ink.knowledge.models.page

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

/** A frontmatter property value. */
@Serializable
sealed interface PropertyValue

@Serializable
@SerialName("textValue")
data class TextValue(
    val value: String,
) : PropertyValue

@Serializable
@SerialName("numberValue")
data class NumberValue(
    val value: Double,
) : PropertyValue

@Serializable
@SerialName("boolValue")
data class BoolValue(
    val value: Boolean,
) : PropertyValue

@Serializable
@SerialName("dateValue")
data class DateValue(
    val value: String, // ISO 8601 date or date-time
) : PropertyValue

@Serializable
@SerialName("linkValue")
data class LinkValue(
    val raw: String, // text inside [[ ]]
) : PropertyValue

@Serializable
@SerialName("listValue")
data class ListValue(
    val items: List<PropertyValue>,
) : PropertyValue

@Serializable
@SerialName("nullValue")
data object NullValue : PropertyValue
