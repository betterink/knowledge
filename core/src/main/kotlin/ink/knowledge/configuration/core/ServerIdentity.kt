package ink.knowledge.configuration.core

import io.ktor.server.engine.ApplicationEngine
import io.ktor.server.engine.sslConnector
import java.nio.channels.FileChannel
import java.nio.file.FileAlreadyExistsException
import java.nio.file.Files
import java.nio.file.NoSuchFileException
import java.nio.file.Path
import java.nio.file.StandardOpenOption
import java.nio.file.attribute.PosixFilePermissions
import java.security.KeyStore
import java.security.MessageDigest
import java.security.PrivateKey
import java.util.HexFormat

private const val KEY_ALIAS = "knowledge"
private const val STORE_PASSWORD = "knowledge"

internal class ServerIdentity private constructor(
    private val keyStore: KeyStore,
) {
    init {
        check(keyStore.getKey(KEY_ALIAS, STORE_PASSWORD.toCharArray()) is PrivateKey) { "Identity keystore is missing its private key" }
    }

    val instanceId: String =
        HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(keyStore.getCertificate(KEY_ALIAS).encoded))

    fun ApplicationEngine.Configuration.configureHttps(
        bindHost: String,
        bindPort: Int,
    ) {
        sslConnector(
            keyStore = keyStore,
            keyAlias = KEY_ALIAS,
            keyStorePassword = { STORE_PASSWORD.toCharArray() },
            privateKeyPassword = { STORE_PASSWORD.toCharArray() },
        ) {
            host = bindHost
            port = bindPort
        }
    }

    companion object {
        fun loadOrCreate(directory: Path): ServerIdentity {
            val path = directory.resolve("identity.p12")
            val keyStore =
                try {
                    readKeyStore(path)
                } catch (_: NoSuchFileException) {
                    publishKeyStore(path)
                    readKeyStore(path)
                }
            return ServerIdentity(keyStore)
        }
    }
}

private fun readKeyStore(path: Path): KeyStore =
    Files.newInputStream(path).use { input ->
        KeyStore.getInstance("PKCS12").apply { load(input, STORE_PASSWORD.toCharArray()) }
    }

private fun publishKeyStore(path: Path) {
    val directory = Files.createDirectories(path.parent)
    val permissions = PosixFilePermissions.asFileAttribute(PosixFilePermissions.fromString("rwx------"))
    val staging = Files.createTempDirectory(directory, ".identity-", permissions)
    val temporary = staging.resolve(path.fileName)
    try {
        generateKeyStore(temporary)
        Files.setPosixFilePermissions(temporary, PosixFilePermissions.fromString("rw-------"))
        FileChannel.open(temporary, StandardOpenOption.WRITE).use { it.force(true) }
        try {
            Files.createLink(path, temporary)
        } catch (_: FileAlreadyExistsException) {
            // A concurrent startup already published its identity.
        }
    } finally {
        Files.deleteIfExists(temporary)
        Files.delete(staging)
    }
}

private fun generateKeyStore(path: Path) {
    val keytool = Path.of(System.getProperty("java.home"), "bin", "keytool")
    val process =
        ProcessBuilder(
            keytool.toString(),
            "-genkeypair",
            "-alias",
            KEY_ALIAS,
            "-dname",
            "CN=Knowledge",
            "-keyalg",
            "RSA",
            "-keysize",
            "2048",
            "-sigalg",
            "SHA256withRSA",
            "-ext",
            "SAN=dns:localhost,ip:127.0.0.1",
            "-ext",
            "EKU=serverAuth",
            "-validity",
            "3650",
            "-storetype",
            "PKCS12",
            "-keystore",
            path.toString(),
            "-storepass",
            STORE_PASSWORD,
            "-noprompt",
        ).inheritIO().start()
    check(process.waitFor() == 0) { "Could not generate server identity with keytool" }
}
