package ink.knowledge.configuration.properties

import kotlinx.serialization.Serializable

@Serializable
data class ConversionProperties(
    val writeRoot: String,
    val publicationHelper: String = "",
)
