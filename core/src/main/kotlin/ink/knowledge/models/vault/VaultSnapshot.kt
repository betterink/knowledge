package ink.knowledge.models.vault

import ink.knowledge.models.base.Dataview
import ink.knowledge.models.page.PropertyValue
import ink.knowledge.models.workspace.Workspace

data class VaultSnapshot(
    val index: VaultIndex,
    val workspace: Workspace,
    val properties: Map<String, Map<String, PropertyValue>>, // page path -> frontmatter, internal only
    val views: Map<String, Dataview>, // view id -> evaluated Base embed
    val identities: Map<String, FileIdentity>, // path -> stable file identity, internal only
)
