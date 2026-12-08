package ink.knowledge.models

import kotlinx.serialization.json.Json

val ApiJson =
    Json {
        classDiscriminator = "kind"
        encodeDefaults = true
    }
