plugins {
    kotlin("jvm")
}

repositories { mavenCentral() }

kotlin { jvmToolchain(21) }

val ktlintVersion = "1.5.0"

dependencies {
    compileOnly("com.pinterest.ktlint:ktlint-cli-ruleset-core:$ktlintVersion")
    compileOnly("com.pinterest.ktlint:ktlint-rule-engine-core:$ktlintVersion")
    testImplementation("com.pinterest.ktlint:ktlint-cli-ruleset-core:$ktlintVersion")
    testImplementation("com.pinterest.ktlint:ktlint-rule-engine:$ktlintVersion")
    testImplementation(kotlin("test"))
    testRuntimeOnly("ch.qos.logback:logback-classic:1.6.8")
}

tasks.test { filter.isFailOnNoMatchingTests = false }
