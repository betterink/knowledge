package ink.knowledge.util.vault

import ink.knowledge.models.vault.FileIdentity
import ink.knowledge.models.vault.VaultIndex
import ink.knowledge.models.vault.VaultScan
import ink.knowledge.models.vault.Version
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertTrue

class IdentityMatcherTest {
    /** Path -> (file key, hash). */
    private fun scan(vararg files: Pair<String, Pair<String?, String>>) =
        VaultScan(
            VaultIndex(emptyList(), files.associate { (path, file) -> path to Version(file.second, 1, 1) }),
            files.mapNotNull { (path, file) -> file.first?.let { path to it } }.toMap(),
        )

    private fun firstRun(vararg files: Pair<String, Pair<String?, String>>) = matchIdentities(emptyMap(), scan(*files))

    private fun Map<String, FileIdentity>.ids() = mapValues { it.value.id }

    private fun assertNew(
        before: Map<String, FileIdentity>,
        after: Map<String, FileIdentity>,
        vararg paths: String,
    ) {
        val ids = paths.map { after.getValue(it).id }
        assertTrue(ids.none { it in before.ids().values }, "${paths.toList()} reuse an old ID")
        assertEquals(ids.size, ids.toSet().size)
    }

    @Test
    fun firstRunGivesEveryFileItsOwnId() {
        val identities = firstRun("a.md" to ("k1" to "h"), "b.md" to ("k2" to "h"), "c.md" to (null to "h2"))
        assertEquals(
            3,
            identities
                .ids()
                .values
                .toSet()
                .size,
        )
        assertEquals(FileIdentity(identities.getValue("c.md").id, null, "h2"), identities.getValue("c.md"))
    }

    @Test
    fun keptPathKeepsItsIdThroughNewKeyAndHash() {
        val before = firstRun("a.md" to ("k1" to "h1"))
        val after = matchIdentities(before, scan("a.md" to ("k2" to "h2")))
        assertEquals(mapOf("a.md" to FileIdentity(before.getValue("a.md").id, "k2", "h2")), after)
    }

    @Test
    fun movedAndEditedFileFollowsItsKey() {
        val before = firstRun("A/a.md" to ("k1" to "h1"))
        assertEquals(before.getValue("A/a.md").id, matchIdentities(before, scan("B/a.md" to ("k1" to "h2"))).getValue("B/a.md").id)
    }

    @Test
    fun renamedFileFollowsItsKeyBesideACopy() {
        val before = firstRun("a.md" to ("k1" to "h1"))
        val after = matchIdentities(before, scan("b.md" to ("k1" to "h1"), "c.md" to ("k2" to "h1")))
        assertEquals(before.getValue("a.md").id, after.getValue("b.md").id)
        assertNew(before, after, "c.md")
    }

    @Test
    fun reusedKeyWithNewNameAndContentGetsNewId() {
        val before = firstRun("Notes/deleted.md" to ("k1" to "h1"))
        assertNew(before, matchIdentities(before, scan("Inbox/unrelated.md" to ("k1" to "h2"))), "Inbox/unrelated.md")
    }

    @Test
    fun renamedAndEditedFileGetsNewId() {
        val before = firstRun("A/a.md" to ("k1" to "h1"))
        assertNew(before, matchIdentities(before, scan("A/b.md" to ("k1" to "h2"))), "A/b.md")
    }

    @Test
    fun keyMatchesFirstAndHashMatchesTheRest() {
        val before = firstRun("A/a.md" to ("k1" to "h1"), "A/b.md" to ("k2" to "h2"))
        val after = matchIdentities(before, scan("B/b.md" to ("k2" to "h1"), "d.md" to ("k3" to "h1"), "e.md" to ("k4" to "h2")))
        assertEquals(before.getValue("A/b.md").id, after.getValue("B/b.md").id)
        assertEquals(before.getValue("A/a.md").id, after.getValue("d.md").id)
        assertNew(before, after, "e.md")
    }

    @Test
    fun oneOfTwoIdenticalFilesMovedWithoutKeys() {
        val before = firstRun("a.md" to (null to "h"), "b.md" to (null to "h"))
        val after = matchIdentities(before, scan("b.md" to (null to "h"), "c.md" to (null to "h")))
        assertEquals(mapOf("b.md" to before.getValue("b.md").id, "c.md" to before.getValue("a.md").id), after.ids())
    }

    @Test
    fun twoFilesMovedWithoutKeysFollowTheirHashes() {
        val before = firstRun("a.md" to (null to "h1"), "b.md" to (null to "h2"))
        val after = matchIdentities(before, scan("c.md" to (null to "h1"), "d.md" to (null to "h2")))
        assertEquals(mapOf("c.md" to before.getValue("a.md").id, "d.md" to before.getValue("b.md").id), after.ids())
    }

    @Test
    fun swappedContentsWithoutKeysStayWithTheirPaths() {
        val before = firstRun("a.md" to (null to "h1"), "b.md" to (null to "h2"))
        assertEquals(before.ids(), matchIdentities(before, scan("a.md" to (null to "h2"), "b.md" to (null to "h1"))).ids())
    }

    @Test
    fun sharedHashOnEitherSideGetsNewIds() {
        val twoVanished = firstRun("a.md" to (null to "h"), "b.md" to (null to "h"))
        assertNew(twoVanished, matchIdentities(twoVanished, scan("c.md" to (null to "h"))), "c.md")
        val oneVanished = firstRun("a.md" to (null to "h"))
        assertNew(oneVanished, matchIdentities(oneVanished, scan("c.md" to (null to "h"), "d.md" to (null to "h"))), "c.md", "d.md")
    }

    @Test
    fun hardLinksSharingAKeyGetNewIds() {
        val before = firstRun("a.md" to ("k1" to "h1"))
        assertNew(before, matchIdentities(before, scan("b.md" to ("k1" to "h2"), "c.md" to ("k1" to "h3"))), "b.md", "c.md")
    }

    @Test
    fun unmatchedVanishedPathIsDropped() {
        val before = firstRun("a.md" to ("k1" to "h1"), "b.md" to ("k2" to "h2"))
        val after = matchIdentities(before, scan("b.md" to ("k2" to "h2"), "c.md" to ("k3" to "h3")))
        assertEquals(setOf("b.md", "c.md"), after.keys)
        assertNew(before, after, "c.md")
    }
}
