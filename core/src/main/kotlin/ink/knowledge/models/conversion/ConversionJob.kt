package ink.knowledge.models.conversion

import kotlinx.serialization.SerialName
import kotlinx.serialization.Serializable

@Serializable
data class ConversionJob(
    val jobId: String,
    val requestId: String,
    val status: ConversionStatus,
    val groups: List<ConversionGroupStatus>,
)

@Serializable
data class ConversionGroupStatus(
    val groupId: String,
    val revision: Long,
    val status: ConversionStatus,
)

@Serializable
enum class ConversionStatus {
    @SerialName("queued")
    QUEUED,

    @SerialName("superseded")
    SUPERSEDED,
}
