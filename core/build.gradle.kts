plugins {
    kotlin("jvm") version "2.4.21"
    kotlin("plugin.serialization") version "2.4.21"
    id("io.ktor.plugin") version "3.6.1"
    id("org.jlleitschuh.gradle.ktlint") version "14.2.0"
}

group = "ink.knowledge"
version = "0.1.0"

repositories { mavenCentral() }

kotlin { jvmToolchain(21) }

application {
    mainClass.set("ink.knowledge.ApplicationKt")
    // Rendering would otherwise open a Mac app
    applicationDefaultJvmArgs = listOf("-Djava.awt.headless=true")
}

dependencies {
    implementation("io.ktor:ktor-server-core")
    implementation("io.ktor:ktor-server-netty")
    implementation("io.ktor:ktor-server-content-negotiation")
    implementation("io.ktor:ktor-server-body-limit")
    implementation("io.ktor:ktor-server-status-pages")
    implementation("io.ktor:ktor-server-di")
    implementation("io.ktor:ktor-server-sse")
    implementation("io.ktor:ktor-server-partial-content")
    implementation("io.ktor:ktor-server-conditional-headers")
    implementation("io.ktor:ktor-server-auth")
    implementation("io.ktor:ktor-client-cio")
    implementation("io.ktor:ktor-serialization-kotlinx-json")
    implementation("ch.qos.logback:logback-classic:1.6.8")
    implementation("com.charleskorn.kaml:kaml:0.79.0")
    implementation("org.apache.pdfbox:pdfbox:3.0.8")
    implementation("org.commonmark:commonmark:0.33.0")
    implementation("org.commonmark:commonmark-ext-task-list-items:0.33.0")
    implementation("org.eclipse.jgit:org.eclipse.jgit:7.8.1.202611041320-r")
    implementation("com.anthropic:anthropic-java:3.16.0")
    implementation("org.xerial:sqlite-jdbc:3.55.0.0")
    implementation("org.flywaydb:flyway-core:13.14.0")
    implementation("org.jetbrains.exposed:exposed-core:1.6.2")
    implementation("org.jetbrains.exposed:exposed-jdbc:1.6.2")
    testImplementation("io.ktor:ktor-server-test-host")
    testImplementation("io.ktor:ktor-client-mock")
    testImplementation(kotlin("test"))
    testImplementation("org.jetbrains.exposed:exposed-migration-jdbc:1.6.2")
    ktlintRuleset(project(":lint-rules"))
}

val clientModels = layout.projectDirectory.dir("../client/tablet/api")

tasks.register<JavaExec>("generateClientModels") {
    group = "build"
    description = "Regenerates the tablet's C++ API models from the API serializers."
    classpath = sourceSets.test.get().runtimeClasspath
    mainClass.set("ink.knowledge.codegen.CppModelGeneratorKt")
    args(clientModels.asFile.path)
}

tasks.register<JavaExec>("evaluateRecognition") {
    group = "verification"
    description = "Scores recognition with <mode> (corpus | <seed> [perFamily]) [tags]."
    classpath = sourceSets.test.get().runtimeClasspath
    mainClass.set("ink.knowledge.evaluation.RecognitionEvaluationKt")
    jvmArgs("-Djava.awt.headless=true")
}

val exchangeBinary = file("build/vault-exchange")
val publicationHelper =
    tasks.register<Exec>("publicationHelper") {
        val source = layout.projectDirectory.file("src/main/c/vault-exchange.c")
        inputs.file(source)
        outputs.file(exchangeBinary)
        commandLine("cc", "-Wall", "-Wextra", "-Werror", "-o", exchangeBinary, source.asFile)
    }

tasks.processResources { from(publicationHelper) }

tasks.test {
    jvmArgs("-Djava.awt.headless=true")
    inputs.dir("../dataset/recognition")
    systemProperty("clientModels", clientModels.asFile.path)
    systemProperty("publicationHelper", exchangeBinary.absolutePath)
}
