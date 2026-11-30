package ink.knowledge.models.vault

import ink.knowledge.models.workspace.Workspace

data class VaultSnapshot(
    val index: VaultIndex,
    val workspace: Workspace,
)
