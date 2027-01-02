package ink.knowledge.codegen

import ink.knowledge.models.base.Dataview
import ink.knowledge.models.base.ViewEntry
import ink.knowledge.models.conflict.ConflictResolution
import ink.knowledge.models.conflict.MergeConflict
import ink.knowledge.models.conversion.ApplicationReceipt
import ink.knowledge.models.conversion.ApplyRequest
import ink.knowledge.models.conversion.ConversionJob
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.device.CreatePairingRequest
import ink.knowledge.models.device.PairResponse
import ink.knowledge.models.device.PairingReceipt
import ink.knowledge.models.device.RedeemPairingCode
import ink.knowledge.models.drawing.DrawingSave
import ink.knowledge.models.drawing.DrawingScene
import ink.knowledge.models.library.LibraryFile
import ink.knowledge.models.library.LibrarySave
import ink.knowledge.models.vault.NoteChanges
import ink.knowledge.models.vault.VaultChange
import ink.knowledge.models.vault.VaultIndex
import ink.knowledge.models.workspace.Workspace
import kotlinx.serialization.KSerializer
import kotlinx.serialization.builtins.ListSerializer

val requestRoots: List<KSerializer<*>> =
    listOf(
        ConversionRequest.serializer(),
        ApplyRequest.serializer(),
        ConflictResolution.serializer(),
        DrawingSave.serializer(),
        LibrarySave.serializer(),
        CreatePairingRequest.serializer(),
        RedeemPairingCode.serializer(),
    )

val clientRoots: List<KSerializer<*>> =
    listOf(
        PairingReceipt.serializer(),
        PairResponse.serializer(),
        Workspace.serializer(),
        ConversionJob.serializer(),
        ApplicationReceipt.serializer(),
        NoteChanges.serializer(),
        MergeConflict.serializer(),
        DrawingScene.serializer(),
        LibraryFile.serializer(),
        VaultIndex.serializer(),
        VaultChange.serializer(),
        Dataview.serializer(),
        ListSerializer(ViewEntry.serializer()),
    )
