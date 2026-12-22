package ink.knowledge.configuration.properties

import kotlinx.serialization.Serializable

@Serializable
data class ConversionProperties(
    val publicationHelper: String = "",
)
