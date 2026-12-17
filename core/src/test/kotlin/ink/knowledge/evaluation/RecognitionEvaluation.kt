package ink.knowledge.evaluation

import ink.knowledge.configuration.properties.AiProperties
import ink.knowledge.enums.ai.ModelRole
import ink.knowledge.service.ai.AiService
import ink.knowledge.service.ai.AnthropicService
import ink.knowledge.service.ai.OpenRouterService
import ink.knowledge.service.ai.SelfHostedService
import ink.knowledge.service.conversion.RecognitionService
import io.ktor.client.engine.cio.CIO
import io.ktor.server.config.ApplicationConfig
import io.ktor.server.config.getAs
import kotlinx.coroutines.runBlocking
import kotlin.io.path.Path
import kotlin.io.path.createParentDirectories

/** Scores recognition with <mode> (corpus | <seed> [perFamily]) [tags]. */
fun main(args: Array<String>) {
    val (mode, source) = args
    val tags: List<String>
    val available: List<RecognitionCase>
    val label: String
    val run: String
    if (source == "corpus") {
        tags = args.drop(2)
        available = recognitionCorpus()
        label = "Recognition corpus"
        run = "corpus"
    } else {
        val perFamily = args.getOrElse(2) { "2" }.toInt()
        tags = args.drop(3)
        available = recognitionCases(source.toLong(), perFamily)
        label = "Recognition generator $RECOGNITION_GENERATOR_VERSION, seed $source, $perFamily per family"
        run = "seed$source"
    }
    val cases = available.filter { it.tags().containsAll(tags) }
    check(cases.isNotEmpty()) { "No case has every tag of $tags" }
    val header = "$label, ${cases.size} cases" + tags.joinToString("") { ", $it" }
    val results =
        when (mode) {
            "scripted" -> runBlocking { recognitionRun(cases.also { println(header) }, recognise = cases.labelled()) }
            "live" -> live(cases, header)
            else -> error("Mode must be scripted or live, not $mode")
        }
    val suffix = tags.joinToString("") { "-${it.replace(':', '-')}" }
    val file = Path("build/recognition/$mode-$run$suffix.jsonl").createParentDirectories()
    print(results.report())
    results.writeJsonLines(file)
    println(file.toAbsolutePath())
}

/** One multimodal call per case, configured as the server is. */
private fun live(
    cases: List<RecognitionCase>,
    header: String,
): List<RecognitionResult> {
    val ai = ApplicationConfig(null).property("ai").getAs<AiProperties>()
    ai.unset(ModelRole.MULTIMODAL)?.let { error("Multimodal role is not configured: set $it") }
    val route = ai.route(ModelRole.MULTIMODAL)
    val backend =
        when (route.provider) {
            AiProperties.Provider.OPENROUTER -> OpenRouterService(ai.openrouter, CIO.create { requestTimeout = 120_000 })
            AiProperties.Provider.ANTHROPIC -> AnthropicService(ai.anthropic)
            AiProperties.Provider.SELF_HOSTED -> SelfHostedService(ai.selfhosted, CIO.create { requestTimeout = 120_000 })
        }
    println("$header, ${route.provider.name.lowercase()} ${route.model}, ${cases.size} model calls")
    return backend.use {
        runBlocking { recognitionRun(cases, recognise = RecognitionService(AiService(ai, mapOf(route.provider to backend)))::recognize) }
    }
}
