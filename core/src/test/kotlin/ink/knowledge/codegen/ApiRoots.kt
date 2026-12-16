package ink.knowledge.codegen

import ink.knowledge.models.base.Dataview
import ink.knowledge.models.base.ViewEntry
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.ProposalConfirmation
import ink.knowledge.models.vault.VaultChange
import ink.knowledge.models.vault.VaultIndex
import ink.knowledge.models.workspace.Workspace
import kotlinx.serialization.KSerializer
import kotlinx.serialization.builtins.ListSerializer

val requestRoots: List<KSerializer<*>> = listOf(ConversionRequest.serializer())

val clientRoots: List<KSerializer<*>> =
    listOf(
        Workspace.serializer(),
        ConversionJob.serializer(),
        ProposalConfirmation.serializer(),
        VaultIndex.serializer(),
        VaultChange.serializer(),
        Dataview.serializer(),
        ListSerializer(ViewEntry.serializer()),
    )
