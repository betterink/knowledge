package ink.knowledge.controller.workspace

import ink.knowledge.enums.vault.FileFormat
import ink.knowledge.exceptions.NotFoundException
import ink.knowledge.service.vault.FileService
import ink.knowledge.service.vault.VaultStateService
import io.ktor.http.ContentType
import io.ktor.http.content.EntityTagVersion
import io.ktor.http.content.versions
import io.ktor.server.application.install
import io.ktor.server.http.content.LocalPathContent
import io.ktor.server.plugins.conditionalheaders.ConditionalHeaders
import io.ktor.server.plugins.partialcontent.PartialContent
import io.ktor.server.response.respond
import io.ktor.server.routing.Route
import io.ktor.server.routing.get
import io.ktor.server.routing.route

fun Route.workspaceController(
    state: VaultStateService,
    fileService: FileService,
) {
    route("/v1") {
        get("/workspace") {
            call.respond(state.snapshot.value.workspace)
        }

        get("/manifest") {
            call.respond(state.snapshot.value.index)
        }

        route("/files/{path...}") {
            install(PartialContent)
            install(ConditionalHeaders)
            get {
                val path =
                    call.parameters
                        .getAll("path")
                        .orEmpty()
                        .joinToString("/")
                val file = fileService.existingFile(path)
                val version = state.snapshot.value.index.files[path] ?: throw NotFoundException("File not found: $path")
                val format = FileFormat.of(path.substringAfterLast('/'))
                val content = LocalPathContent(file, ContentType.parse(format.mimeType))
                call.respond(content.apply { versions += EntityTagVersion(version.hash) })
            }
        }
    }
}
