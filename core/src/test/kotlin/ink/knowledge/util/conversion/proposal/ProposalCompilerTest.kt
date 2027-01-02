package ink.knowledge.util.conversion.proposal

import ink.knowledge.models.conversion.AddComment
import ink.knowledge.models.conversion.ConversionRequest
import ink.knowledge.models.conversion.DeleteRange
import ink.knowledge.models.conversion.EditCommand
import ink.knowledge.models.conversion.ExplicitCommand
import ink.knowledge.models.conversion.Footnote
import ink.knowledge.models.conversion.InsertBlock
import ink.knowledge.models.conversion.InsertText
import ink.knowledge.models.conversion.MoveRange
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.PreviewHunk
import ink.knowledge.models.conversion.Proposal
import ink.knowledge.models.conversion.Recognised
import ink.knowledge.models.conversion.Rejected
import ink.knowledge.models.conversion.RejectionReason
import ink.knowledge.models.conversion.ReplaceRange
import ink.knowledge.models.conversion.SourceBlock
import ink.knowledge.models.conversion.Splice
import ink.knowledge.models.conversion.ToggleTask
import ink.knowledge.models.conversion.WrapRange
import ink.knowledge.models.page.BlockKind
import ink.knowledge.models.page.FrontmatterTarget
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.models.page.TargetKind
import ink.knowledge.util.conversion.markdown.applySplices
import ink.knowledge.util.conversion.markdown.parser
import ink.knowledge.util.hash.sha256
import org.commonmark.node.Block
import org.commonmark.node.ListBlock
import org.commonmark.node.Node
import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertIs

class ProposalCompilerTest {
    private val item = "- [ ] Ship Friday\r\n"
    private val done = "- [x] Review 😀 notes  \r\n"
    private val note = "---\r\ntitle: Plan\r\n---\r\n# 😀 Week\r\n\r\n$item$done\r\nClosing line.\r\n"
    private val request = ConversionRequest("request", "Note.md", "base", emptyList())
    private val incompatible = Rejected(RejectionReason.INCOMPATIBLE_OPERATION)
    private val itemAt = note.indexOf(item)
    private val doneAt = note.indexOf(done)

    /** «» marks the selected range; the second column is the note after deleting it. */
    private val deletions =
        listOf(
            "Ship **«Friday»**, review Friday." to "Ship, review Friday.",
            "Ship **Friday**, review «Friday»." to "Ship **Friday**, review.",
            "Ship Fr«id»ay now" to "Ship now",
            "one «two» three" to "one three",
            "«two» words\n" to "words\n",
            "two «words»\n" to "two\n",
            "a «word», b" to "a, b",
            "(see «word») x" to "(see) x",
            "**«big» Friday**" to "**Friday**",
            "**big «Friday»**" to "**big**",
            "see [«docs»](u) now" to "see now",
            "run `«x»` now" to "run now",
            "run ` «x» ` now" to "run now",
            "see ==«two»== now" to "see now",
            "a\n\n«middle text»\n\nc\n" to "a\n\nc\n",
            "- one\n- [ ] «two»\n- three\n" to "- one\n- three\n",
            "1. «first»\n2. second\n" to "2. second\n",
            "# «Title»\nbody\n" to "body\n",
            "a\n\n«b»" to "a\n",
            "- [x] Review «😀» notes  \r\n- next\r\n" to "- [x] Review notes  \r\n- next\r\n",
            "Review 😀 «notes»  \r\nnext\r\n" to "Review 😀  \r\nnext\r\n",
            "---\r\nt: x\r\n---\r\n«first»\r\n\r\nsecond\r\n" to "---\r\nt: x\r\n---\r\nsecond\r\n",
            "a b\n«c d»\ne f" to "a b\ne f",
            "«a b»\nc d\n" to "c d\n",
            "- a\r\n  «b»\r\n- c\r\n" to "- a\r\n- c\r\n",
            "- «word», b" to "- b",
            "- «word».\n- next\n" to "- next\n",
            "- «parent»\n  - child\n" to "- \n  - child\n",
            "«one»\\\ntwo\n" to "two\n",
        )

    /** «» marks the moved range and ‸ its gap; the second column is the note after the move. */
    private val moves =
        listOf(
            "‸one «two» three" to "two one three",
            "one «two» three‸" to "one three two",
            "«two» one‸, three" to "one two, three",
            "‸- a\n«- b\n»" to "- b\n- a\n",
            "Fr«id»ay later‸" to "later Friday",
            "‸a **«b»** c" to "**b** a c",
        )

    /** «» marks the moved block and ‸ its gap; the second column is the note after the move. */
    private val blockMoves =
        listOf(
            "‸- a\n«- b»\n" to "- b\n- a\n",
            "«- a»\n- b\n‸- c\n" to "- b\n- a\n- c\n",
            "«- a»\n- b‸" to "- b\n- a\n",
            "‸- a\r\n«- b»" to "- b\r\n- a\r\n",
            "‸- a\n«- b\n  - c»\n" to "- b\n  - c\n- a\n",
            "«- a»\n- b\n  - c\n‸" to "- b\n  - c\n- a\n",
            "- a\n  «- b»\n  - c\n‸- d\n" to "- a\n  - c\n  - b\n- d\n",
            "‸- a\n\n- b\n\n«- c»\n" to "- c\n\n- a\n\n- b\n",
            "«- a»\n\n- b\n\n- c\n‸" to "- b\n\n- c\n\n- a\n",
            "‸1. a\n2. b\n«3. c»\n" to "1. c\n1. a\n2. b\n",
            "«1. a»\n2. b\n‸" to "1. b\n2. a\n",
            "1. a\n«2. b»\n3. c\n‸" to "1. a\n3. c\n4. b\n",
            "«1. a»\n2. b\n3. c\n‸" to "1. b\n2. c\n3. a\n",
            "«1. a»\n2. b\n‸3. c\n" to "1. b\n2. a\n3. c\n",
            "«1. a»\n1. b\n1. c\n‸" to "1. b\n1. c\n1. a\n",
            "«5. a»\n6. b\n‸" to "5. b\n6. a\n",
            "«1. a»\r\n2. b\r\n3. c‸" to "1. b\r\n2. c\r\n3. a\r\n",
            "«1. a»\n2. b\n3. c\n\nP\n\n- d\n‸" to "1. b\n2. c\n\nP\n\n- d\n- a\n",
            "4. d\n‸\nP\n\n«1. a»\n2. b\n" to "4. d\n5. a\n\nP\n\n1. b\n",
            "«1. a»\n2. b\n   - c\n‸   - d\n3. e\n" to "1. b\n   - c\n   - a\n   - d\n2. e\n",
            "«1. a»\n2. b\n3. c\n\nP\n‸" to "1. b\n2. c\n\nP\n\n1. a\n",
            "P\n‸\nQ\n\n«1. a»\n2. b\n" to "P\n\n1. a\n\nQ\n\n1. b\n",
            "1. a\n   «1. b»\n   2. c\n   3. d\n2. e\n‸" to "1. a\n   1. c\n   2. d\n2. e\n3. b\n",
            "«1. a»\n2. b\n   1. c\n   2. d\n‸" to "1. b\n   1. c\n   2. d\n2. a\n",
            "«9. a\n   b»\n10. c\n    d\n11. e\n‸" to "9. c\n   d\n10. e\n11. a\n    b\n",
            "«9. a»\n10. b\n    - c\n‸    - d\n" to "9. b\n   - c\n   - a\n   - d\n",
            "«9.\ta»\n10.\tb\n\t- c\n‸" to "9.\tb\n\t- c\n10.\ta\n",
            "‸- a\n  «- b»\n- c\n" to "- b\n- a\n- c\n",
            "- a\n  «- b\n    - c»\n- d\n‸" to "- a\n- d\n- b\n  - c\n",
            "- a\n\t«- b\n\t\t- c»\n- d\n‸" to "- a\n- d\n- b\n\t- c\n",
            "- a\n  «1. b»\n  2. c\n- d\n‸" to "- a\n  1. c\n- d\n- b\n",
            "«- a\n  - b»\n- c\n‸  - d\n" to "- c\n  - a\n    - b\n  - d\n",
            "«- a\n\t- b»\n- c\n‸\t- d\n" to "- c\n\t- a\n\t\t- b\n\t- d\n",
            "- a\n  - b\n‸\nP\n\n«- c»\n" to "- a\n  - b\n  - c\n\nP\n",
            "1. a\n‸2. b\n\n«- [ ] c\n  - d»\n" to "1. a\n2. [ ] c\n   - d\n2. b\n",
            "9. a\n‸\nP\n\n«* [x] b\n\n  c»\n" to "9. a\n10. [x] b\n\n    c\n\nP\n",
            "* a\n‸* b\n\n«1. c\n   - d»\n" to "* a\n* c\n  - d\n* b\n",
            "«- a»\n- b\n\nP\n‸" to "- b\n\nP\n\n- a\n",
            "P\n‸\nQ\n\n- a\n  «- [ ] b\n    - c»\n" to "P\n\n- [ ] b\n  - c\n\nQ\n\n- a\n",
            "‸A\n\n«B»\n" to "B\n\nA\n",
            "‸A\n\n«B»" to "B\n\nA\n",
            "«A»\r\n\r\nB‸" to "B\r\n\r\nA\r\n",
            "«A\nB»\n\nC\n‸\nD\n" to "C\n\nA\nB\n\nD\n",
            "A\n\n\n‸B\n\n\n«C»\n\n\nD\n" to "A\n\nC\n\nB\n\nD\n",
            "---\nt: x\n---\n‸A\n\n«B»\n" to "---\nt: x\n---\nB\n\nA\n",
            "- a\n‸- b\n\n«P»\n" to "- a\n\nP\n\n- b\n",
            "A\n«# H»\nB\n‸" to "A\n\nB\n\n# H\n",
            "# H\n‸A\n\n«```\nx\n\n y\n```»\n" to "# H\n\n```\nx\n\n y\n```\n\nA\n",
            "- a\n\n  «```\n  x\n  ```»\n- b\n‸" to "- a\n\n- b\n\n```\nx\n```\n",
            "«| a |\n|---|\n| b |»\n\nP\n‸" to "P\n\n| a |\n|---|\n| b |\n",
            "A\n‸\nB\n\n«---»\n" to "A\n\n---\n\nB\n",
            "«![[a.png]]»\n\nP\n‸" to "P\n\n![[a.png]]\n",
            "«> a\n> b»\n\nP\n‸" to "P\n\n> a\n> b\n",
        )

    /** «» marks a block and ‸ a gap it cannot move to. */
    private val refusedMoves =
        listOf(
            "«- a\n‸  - b»\n- c\n",
            "‸«- a»\n- b\n",
            "«- a»\n‸- b\n",
            "«A»\n\n‸B\n",
            "«A»\n\nB‸C\n",
            "«A»\n\nB\n‸C\n",
            "«A»\n\n```\nx\n‸y\n```\n",
            "«A»\n\n> b\n‸> c\n",
            "> a\n>\n> «b»\n\nC\n‸",
            "> [!note]\n> «- a»\n> - b\n\nC\n‸",
            "- a\n‸  - b\n\n«P»\n",
            "- a\n\n‸  b\n\n«- c»\n",
            "«- a»\n  - b\n- c\n‸",
            "«A\n\nB»\n\nC\n‸",
            "A\n‸\nB\n\n«```\ncode»\n",
            "«A»\n\n```\ncode\n‸",
            "‸A\n\n«---»\n\nB\n\n---\n",
        )

    /** «» marks the deleted block; the second column is the note after the deletion. */
    private val blockDeletions =
        listOf(
            "- a\n«- b\n  - c»\n- d\n" to "- a\n- d\n",
            "«- a\n  - b»\n" to "",
            "- a\n«- b»\n  - c\n" to "- a\n  - c\n",
            "- a\n  «1. b»\n  2. c\n" to "- a\n\n  2. c\n",
            "# H\n«- [ ] a»\n- b\n" to "# H\n- b\n",
            "P\n«- a»\n- \n" to "P\n\n- \n",
            "- a\n\n«- b»\n\nP\n" to "- a\n\nP\n",
            "A\n\n«```\nx\n\ny\n```»\n\nB\n" to "A\n\nB\n",
            "«```\nx\n```»\n\nA\n" to "A\n",
            "A\n\n«---»" to "A\n",
            "A\r\n\r\n«---»\r\n\r\nB\r\n" to "A\r\n\r\nB\r\n",
            "A\n«# H»\nB\n" to "A\n\nB\n",
            "A\n\n\n«B»\n\n\nC\n" to "A\n\nC\n",
            "---\nt: x\n---\n«A\nB»\n\nC\n" to "---\nt: x\n---\nC\n",
            "A\n\n«| a |\n|---|»\n\nB\n" to "A\n\nB\n",
            "A\n\n«![[a.png]]»\n\nB\n" to "A\n\nB\n",
            "A\n\n«> a\n> b»\n\nB\n" to "A\n\nB\n",
            "> a\n>\n> «b»\n>\n> c\n" to "> a\n>\n>\n> c\n",
        )

    /** «» marks the target range and ‸ its gap; the second column is the note after the operation. */
    private val edits =
        mapOf(
            InsertText("t", "new") to
                listOf(
                    "Ship ‸Friday now" to "Ship new Friday now",
                    "Ship Friday‸ now" to "Ship Friday new now",
                    "Ship **‸Friday**" to "Ship **new Friday**",
                    "Ship **Friday‸**, now" to "Ship **Friday new**, now",
                    "see [docs‸](u) now" to "see [docs new](u) now",
                    "- one\n- ‸two\n" to "- one\n- new two\n",
                    "- [ ] Ship‸\r\n- next\r\n" to "- [ ] Ship new\r\n- next\r\n",
                ),
            ReplaceRange("t", "Monday") to
                listOf(
                    "Ship «**Friday**», now" to "Ship Monday, now",
                    "Fr«id»ay" to "FrMondayay",
                    "see [«docs»](u) now" to "see [Monday](u) now",
                    "- [ ] Ship «Friday»\r\n- next\r\n" to "- [ ] Ship Monday\r\n- next\r\n",
                    "Review «😀» notes\r\n" to "Review Monday notes\r\n",
                ),
            WrapRange("t") to
                listOf(
                    "Ship **«Friday»**, now" to "Ship **==Friday==**, now",
                    "Ship «**Friday**», now" to "Ship ==**Friday**==, now",
                    "*a «b» c*" to "*a ==b== c*",
                    "see [«docs»](u) now" to "see [==docs==](u) now",
                    "«see [docs](u)» now" to "==see [docs](u)== now",
                    "run «`x`» now" to "run ==`x`== now",
                    "- [ ] «Ship Friday»\r\n- next\r\n" to "- [ ] ==Ship Friday==\r\n- next\r\n",
                ),
            Footnote("t", "Note") to
                listOf(
                    "Ship **«Friday»**, now\n" to "Ship **Friday[^1]**, now\n\n[^1]: Note\n",
                    "see [docs](u) «now»" to "see [docs](u) now[^1]\n\n[^1]: Note\n",
                    "- one\n- «two»\n" to "- one\n- two[^1]\n\n[^1]: Note\n",
                    "Ship «Friday»\r\n" to "Ship Friday[^1]\r\n\r\n[^1]: Note\r\n",
                    "a[^1] «b» c[^3]\n\n[^1]: x\n[^3]: y\n" to "a[^1] b[^4] c[^3]\n\n[^1]: x\n[^3]: y\n[^4]: Note\n",
                    "«a»\n\n```\ncode\n```\n" to "a[^1]\n\n```\ncode\n```\n\n[^1]: Note\n",
                    "a[^note] «b»\r\n\r\n[^note]: x\r\n\r\n" to "a[^note] b[^1]\r\n\r\n[^note]: x\r\n[^1]: Note\r\n\r\n",
                ),
            AddComment("t", "Note") to
                listOf(
                    "Ship **«Friday»**\n\nnext\n" to "Ship **==Friday==[^1]**\n\nnext\n\n[^1]: Note\n",
                    "«Ship Friday» now\n" to "==Ship Friday==[^1] now\n\n[^1]: Note\n",
                    "# «Title»\r\nbody\r\n" to "# ==Title==[^1]\r\nbody\r\n\r\n[^1]: Note\r\n",
                    "- a\n- «b»\n- c\n" to "- a\n- ==b==[^1]\n- c\n\n[^1]: Note\n",
                    "1. a\n   - «b»\n2. c\n" to "1. a\n   - ==b==[^1]\n2. c\n\n[^1]: Note\n",
                    "- [ ] Ship «Friday»\r\n- next\r\n" to "- [ ] Ship ==Friday==[^1]\r\n- next\r\n\r\n[^1]: Note\r\n",
                    "- «a»\n  > old\n" to "- ==a==[^1]\n  > old\n\n[^1]: Note\n",
                    "> «quoted»" to "> ==quoted==[^1]\n\n[^1]: Note\n",
                    "> - a\n> - «b»\n" to "> - a\n> - ==b==[^1]\n\n[^1]: Note\n",
                    "a[^1] «b» c[^3]\n\n[^1]: x\n[^3]: y\n" to "a[^1] ==b==[^4] c[^3]\n\n[^1]: x\n[^3]: y\n[^4]: Note\n",
                    "a «b»[^1]\n\n[^1]: x y\n" to "a ==b==[^2][^1]\n\n[^1]: x y\n[^2]: Note\n",
                    "a ==«b»==[^1]\n\n[^1]: x y\n" to "a ==b==[^2][^1]\n\n[^1]: x y\n[^2]: Note\n",
                    "a «==b==» c\n" to "a ==b==[^1] c\n\n[^1]: Note\n",
                    "==a «b» c==\n" to "==a b[^1] c==\n\n[^1]: Note\n",
                    "«a ==b==» c\n" to "a ==b==[^1] c\n\n[^1]: Note\n",
                    "if a == «b» == c\n" to "if a == ==b==[^1] == c\n\n[^1]: Note\n",
                    "see [«docs»](u)" to "see ==[docs](u)==[^1]\n\n[^1]: Note\n",
                    "see [[Page|the «alias»]] now\n" to "see ==[[Page|the alias]]==[^1] now\n\n[^1]: Note\n",
                    "run `«x» y` now\n" to "run ==`x y`==[^1] now\n\n[^1]: Note\n",
                    "Ship **«Friday**, now»\n" to "Ship ==**Friday**, now==[^1]\n\n[^1]: Note\n",
                ),
            InsertBlock("t", "Buy bread") to
                listOf(
                    "- a‸\n- b\n" to "- a\n- Buy bread\n- b\n",
                    "- a\n- ‸b\n" to "- a\n- Buy bread\n- b\n",
                    "- a‸\r\n- b\r\n" to "- a\r\n- Buy bread\r\n- b\r\n",
                    "a‸\n\nb\n" to "a\n\nBuy bread\n\nb\n",
                    "a‸\r\n\r\nb\r\n" to "a\r\n\r\nBuy bread\r\n\r\nb\r\n",
                    "Intro.‸\n\n- a\n- b\n" to "Intro.\n\nBuy bread\n\n- a\n- b\n",
                    "Intro.\n\n- ‸a\n- b\n" to "Intro.\n\n- Buy bread\n- a\n- b\n",
                    "Ship **Friday**‸\n# Next\n" to "Ship **Friday**\n\nBuy bread\n\n# Next\n",
                    "see [docs](u)‸" to "see [docs](u)\n\nBuy bread\n",
                    "1. a\n2. b‸" to "1. a\n2. b\n3. Buy bread\n",
                    "3) ‸a\n" to "3) Buy bread\n3) a\n",
                    "- [x] Ship‸\r\n- [ ] next\r\n" to "- [x] Ship\r\n- [ ] Buy bread\r\n- [ ] next\r\n",
                    "- a\n  * ‸b\n" to "- a\n  * Buy bread\n  * b\n",
                ),
        )

    /** «» marks a commented block, with its type when it matters; the last column is the note after the comment. */
    private val blockComments =
        listOf(
            Triple("«Ship **Friday**»\n\nnext\n", null, "Ship **Friday**[^1]\n\nnext\n\n[^1]: Note\n"),
            Triple("«a\nb  »\n", null, "a\nb[^1]  \n\n[^1]: Note\n"),
            Triple("«# Title»\r\nbody\r\n", null, "# Title[^1]\r\nbody\r\n\r\n[^1]: Note\r\n"),
            Triple("- a\n«- b»\n  - c\n", null, "- a\n- b[^1]\n  - c\n\n[^1]: Note\n"),
            Triple("«- a\n  > old»\n- b\n", null, "- a\n  > old[^1]\n- b\n\n[^1]: Note\n"),
            Triple("«> a\n> b»\n", null, "> a\n> b[^1]\n\n[^1]: Note\n"),
            Triple("«a ==b==[^1]»\n\n[^1]: x y\n", null, "a ==b==[^1][^2]\n\n[^1]: x y\n[^2]: Note\n"),
            Triple("«| a | b |\n|---|---|\n| c | d |»\n", BlockKind.TABLE, "| a | b |\n|---|---|\n| c | d[^1] |\n\n[^1]: Note\n"),
            Triple("«| a | b |\n|---|---|»\n", BlockKind.TABLE, "| a | b[^1] |\n|---|---|\n\n[^1]: Note\n"),
        )

    /** Target kinds each operation accepts; every other kind is incompatible. */
    private val accepted =
        mapOf(
            InsertText("t", "new") to setOf(TargetKind.GAP),
            ReplaceRange("t", "new") to setOf(TargetKind.WORD, TargetKind.RANGE),
            WrapRange("t") to setOf(TargetKind.WORD, TargetKind.RANGE),
            DeleteRange("t") to setOf(TargetKind.WORD, TargetKind.RANGE, TargetKind.BLOCK),
            ToggleTask("t") to setOf(TargetKind.TASK_BOX),
            AddComment("t", "new") to setOf(TargetKind.WORD, TargetKind.RANGE, TargetKind.BLOCK),
            Footnote("t", "new") to setOf(TargetKind.WORD, TargetKind.RANGE),
            InsertBlock("t", "new") to setOf(TargetKind.GAP),
        )

    @Test
    fun deletingTheFirstFridayRemovesItsEmptyBoldAndOneSpace() {
        val source = "Ship **Friday**, review Friday."
        val result = "Ship, review Friday."
        val candidates = listOf(target("first", TargetKind.WORD, 7, "Friday"), target("second", TargetKind.WORD, 24, "Friday"))
        assertEquals(
            Proposal(
                proposalId("request", "group", 1, 0),
                "base",
                emptyList(),
                listOf(Splice(4, 15, "")),
                sha256(result.encodeToByteArray()),
                listOf(PreviewHunk(0, listOf(source), listOf(result), listOf(SourceBlock("Paragraph", 0, 31)))),
            ),
            ExplicitCommand("group", 1, candidates, DeleteRange("first")).propose(source),
        )
    }

    @Test
    fun replacingTheFirstFridayKeepsItsBoldAndTheSecondFriday() {
        val source = "Ship **Friday**, review Friday."
        val result = "Ship **Monday**, review Friday."
        val candidates = listOf(target("first", TargetKind.WORD, 7, "Friday"), target("second", TargetKind.WORD, 24, "Friday"))
        assertEquals(
            Proposal(
                proposalId("request", "group", 1, 0),
                "base",
                listOf("s1", "s2"),
                listOf(Splice(7, 13, "Monday")),
                sha256(result.encodeToByteArray()),
                listOf(PreviewHunk(0, listOf(source), listOf(result), listOf(SourceBlock("Paragraph", 0, 31)))),
            ),
            ReplaceRange("first", "Monday").compile(candidates, listOf("s1", "s2"), proposalId("request", "group", 1, 0), source, request),
        )
    }

    @Test
    fun inferredEditsChangeOnlyTheirTargetAcrossMarkupListsAndCrlf() {
        edits.forEach { (operation, fixtures) ->
            fixtures.forEach { (marked, expected) ->
                val source = marked.filter { it !in "«»‸" }
                val proposal = assertIs<Proposal>(operation.inferred(source, marked.candidate()), marked)
                assertEquals(expected, assertOnlyHunksChange(source, proposal), marked)
            }
        }
    }

    @Test
    fun operationsRejectTargetKindsTheyDoNotAccept() {
        val source = "- [ ] Ship Friday\n"
        val candidates =
            listOf(
                target("t", TargetKind.WORD, 11, "Friday"),
                target("t", TargetKind.RANGE, 6, "Ship Friday"),
                gap("t", 6),
                target("t", TargetKind.TASK_BOX, 2, "[ ]"),
                target("t", TargetKind.BLOCK, 0, "- [ ] Ship Friday"),
            )
        accepted.forEach { (operation, kinds) ->
            candidates.forEach { candidate ->
                val outcome = operation.inferred(source, candidate)
                if (candidate.kind in kinds) {
                    assertIs<Proposal>(outcome, "$operation on ${candidate.kind}")
                } else {
                    assertEquals(incompatible, outcome, "$operation on ${candidate.kind}")
                }
            }
        }
    }

    @Test
    fun rejectsUnknownCandidatesCutMarkupAndLineBreaksWithoutAProposal() {
        listOf(
            Triple(ReplaceRange("missing", "Monday"), "Ship «Friday» now", RejectionReason.UNKNOWN_CANDIDATE),
            Triple(InsertText("t", "a\nb"), "Ship ‸Friday now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertText("t", ""), "Ship ‸Friday now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(ReplaceRange("t", ""), "Ship «Friday» now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(ReplaceRange("t", "a\r\nb"), "Ship «Friday» now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(ReplaceRange("t", "a\rb"), "Ship «Friday» now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(WrapRange("t"), "Ship «**Fri»day**", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(WrapRange("t"), "Ship **Fri«day**, now»", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(WrapRange("t"), "see [«docs](u)» now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(WrapRange("t"), "run `«x` now»", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(WrapRange("t"), "run `«x»` now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(Footnote("t", "Note"), "run `«x»` now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(Footnote("t", "Note"), "«word»(x) now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(Footnote("t", "Note"), "«word»[x] now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(Footnote("t", "Note"), "end «word\n\n»", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(Footnote("t", "Note"), "«word»\n\n```\ncode\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(AddComment("t", "Note"), "«word»(x) now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(AddComment("t", "Note"), "«word»[x] now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(AddComment("t", "Note"), "«word»\n\n```\ncode\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "- - b‸\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "- - ‸b\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "Ship ‸Friday now", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "Ship **Friday‸**\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "a‸\nb\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "‸a\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "- a‸\n  - b\n", RejectionReason.INCOMPATIBLE_OPERATION),
            Triple(InsertBlock("t", "Note"), "-\n  a‸\n", RejectionReason.INCOMPATIBLE_OPERATION),
        ).plus(
            listOf("", "a\nb").flatMap { text ->
                listOf(AddComment("t", text) to "«a»\n", Footnote("t", text) to "«a»\n", InsertBlock("t", text) to "a‸\n")
                    .map { (operation, marked) -> Triple(operation, marked, RejectionReason.INCOMPATIBLE_OPERATION) }
            },
        ).forEach { (operation, marked, reason) ->
            assertEquals(Rejected(reason), operation.inferred(marked.filter { it !in "«»‸" }, marked.candidate()), marked)
        }
    }

    @Test
    fun blockCommentsReferenceAFootnoteAtTheEndOfTheirText() {
        blockComments.forEach { (marked, kind, expected) ->
            val source = marked.filter { it !in "«»" }
            val proposal = assertIs<Proposal>(AddComment("t", "Note").inferred(source, marked.block(kind)), marked)
            assertEquals(expected, assertOnlyHunksChange(source, proposal), marked)
        }
    }

    @Test
    fun writingAtTheEndOfTheNoteBecomesAParagraph() {
        val table = "| a |\n|---|\n| b |"
        val alone = listOf("", "\n", "a\n\n").associateWith { "${it}Note\n" }
        val apart =
            listOf(
                "a",
                "- a",
                "> - a",
                "- - b",
                table,
                "```\ncode\n```",
                "> quoted",
                "![[photo.png]]",
                "a\n\n---",
                "---\nt: x\n---",
                "<!-- a -->",
            ).flatMap { listOf(it, "$it\n") }
                .associateWith { "${it.removeSuffix("\n")}\n\nNote\n" }
        (alone + apart + ("a\r\n" to "a\r\n\r\nNote\r\n")).forEach { (source, expected) ->
            listOf(InsertBlock("t", "Note"), InsertText("t", "Note")).forEach { operation ->
                val proposal = assertIs<Proposal>(operation.inferred(source, noteEnd(source)), "$operation in $source")
                assertEquals(expected, assertOnlyHunksChange(source, proposal), "$operation in $source")
            }
        }
    }

    @Test
    fun aNoteThatEndsInsideAnUnclosedBlockTakesNoWriting() {
        listOf("```\ncode\n", "~~~\ncode", "<!-- a\n", "<pre>\na\n").forEach { source ->
            listOf(InsertBlock("t", "Note"), InsertText("t", "Note")).forEach { operation ->
                assertEquals(Rejected(RejectionReason.INCOMPATIBLE_OPERATION), operation.inferred(source, noteEnd(source)), source)
            }
        }
    }

    @Test
    fun linesAddedAtTheEndOfTheNoteBecomeParagraphsInOrder() {
        listOf("" to "", "a\n" to "a\n\n", "a\n\n" to "a\n\n", "```\ncode\n```\n" to "```\ncode\n```\n\n").forEach { (source, before) ->
            val splices =
                listOf("one", "two", "three").fold(emptyList<Splice>()) { earlier, text ->
                    val outcome = InsertBlock("t", text).compile(listOf(noteEnd(source)), listOf("s1"), text, source, request, earlier)
                    earlier + assertIs<Proposal>(outcome).splices
                }
            assertEquals("${before}one\n\ntwo\n\nthree\n", applySplices(source, splices), source)
        }
    }

    @Test
    fun aFootnoteStaysApartFromWritingAddedAfterTheDefinitions() {
        val source = "x[^1]\n\n[^1]: y\n"
        val candidates = listOf(noteEnd(source), target("x", TargetKind.WORD, 0, "x"))
        val splices =
            listOf(InsertBlock("t", "Note"), Footnote("x", "one"), Footnote("x", "two")).fold(emptyList<Splice>()) { earlier, operation ->
                earlier + assertIs<Proposal>(operation.compile(candidates, listOf("s1"), "p", source, request, earlier)).splices
            }
        assertEquals("x[^2][^3][^1]\n\n[^1]: y\n\nNote\n\n[^2]: one\n\n[^3]: two\n", applySplices(source, splices.sortedBy(Splice::start)))
    }

    @Test
    fun blocksWithNoRoomForAReferenceRejectComments() {
        listOf("«```\ncode\n```»\n" to BlockKind.CODE_BLOCK, "«---»\n" to BlockKind.THEMATIC_BREAK, "«![[a.png]]»\n" to BlockKind.EMBED)
            .forEach { (marked, kind) ->
                assertEquals(incompatible, AddComment("t", "Note").inferred(marked.filter { it !in "«»" }, marked.block(kind)), marked)
            }
    }

    @Test
    fun commentsKeepTheListOrQuoteAroundTheirTarget() {
        listOf(
            "- a\n- «b»\n- c\n" to "BulletList(tight)[ListItem[Paragraph] ListItem[Paragraph] ListItem[Paragraph]]",
            "- [ ] Ship «Friday»\r\n- next\r\n" to "BulletList(tight)[ListItem[Paragraph] ListItem[Paragraph]]",
            "1. a\n   - «b»\n2. c\n" to
                "OrderedList(tight)[ListItem[Paragraph BulletList(tight)[ListItem[Paragraph]]] ListItem[Paragraph]]",
            "> - a\n> - «b»\n" to "BlockQuote[BulletList(tight)[ListItem[Paragraph] ListItem[Paragraph]]]",
            "# «Title»\r\nbody\r\n" to "Heading Paragraph",
        ).forEach { (marked, outline) ->
            val source = marked.filter { it !in "«»" }
            val proposal = assertIs<Proposal>(AddComment("t", "two words").inferred(source, marked.candidate()), marked)
            assertEquals("$outline Paragraph", parser.parse(assertOnlyHunksChange(source, proposal)).outline(), marked)
        }
    }

    @Test
    fun onlyTheSelectedTargetMustLieInTheBody() {
        val source = "---\ntitle: Plan\n---\nShip Friday\n"
        val title = target("title", TargetKind.WORD, source.indexOf("Plan"), "Plan")
        val word = target("t", TargetKind.WORD, source.indexOf("Friday"), "Friday")
        assertEquals(Rejected(RejectionReason.UNSUPPORTED_TARGET), ReplaceRange("title", "Week").inferred(source, title, word))
        val proposal = assertIs<Proposal>(ReplaceRange("t", "Monday").inferred(source, title, word))
        assertEquals("---\ntitle: Plan\n---\nShip Monday\n", applySplices(source, proposal.splices))
    }

    @Test
    fun inferredDeletesAndTogglesCompileLikeTheirExplicitCommands() {
        deletions.forEach { (marked, _) -> DeleteRange("t").compilesLikeItsCommand(marked.filter { it !in "«»" }, marked.candidate()) }
        listOf("[ ]", "[x]").forEach { box ->
            ToggleTask("t").compilesLikeItsCommand(note, target("t", TargetKind.TASK_BOX, note.indexOf(box), box))
        }
        ToggleTask("t").compilesLikeItsCommand("a `[ ]` b", target("t", TargetKind.TASK_BOX, 3, "[ ]"))
    }

    @Test
    fun deletionsCleanUpWhitespaceMarkupAndEmptiedBlocks() {
        deletions.forEach { (marked, expected) ->
            val source = marked.replace("«", "").replace("»", "")
            val start = marked.indexOf('«')
            val delete = command(DeleteRange("t"), target("t", TargetKind.RANGE, start, source.substring(start, marked.indexOf('»') - 1)))
            assertEquals(expected, assertOnlyHunksChange(source, delete.propose(source)), marked)
        }
    }

    @Test
    fun inlineMovesKeepOneSpaceBetweenWords() {
        moves.forEach { (marked, expected) ->
            val source = marked.filter { it !in "«»‸" }
            val (start, end, at) = "«»‸".map { marked.markAt(it) }
            val move = command(MoveRange("t", "g"), target("t", TargetKind.RANGE, start, source.substring(start, end)), gap("g", at))
            assertEquals(expected, assertOnlyHunksChange(source, move.propose(source)), marked)
        }
    }

    @Test
    fun blockMovesKeepListsJoinedAndOneBlankLineBetweenBlocks() {
        blockMoves.forEach { (marked, expected) ->
            val source = marked.filter { it !in "«»‸" }
            assertEquals(expected, assertOnlyHunksChange(source, marked.blockMove().propose(source)), marked)
        }
    }

    @Test
    fun aMovedFirstItemChangesOnlyTheNumbersOfTheItemsItPasses() {
        assertEquals(
            listOf(Splice(0, 5, ""), Splice(5, 6, "1"), Splice(10, 11, "2"), Splice(15, 15, "3. a\n")),
            "«1. a»\n2. b\n3. c\n‸4. d\n".blockMove().propose("1. a\n2. b\n3. c\n4. d\n").splices,
        )
    }

    @Test
    fun itemsTakeTheTypeOfTheListTheyJoin() {
        listOf(
            "1. a\n‸2. b\n\n«- [ ] c\n  - d»\n" to
                "OrderedList(tight)[ListItem[Paragraph] ListItem[Paragraph BulletList(tight)[ListItem[Paragraph]]] ListItem[Paragraph]]",
            "* a\n‸* b\n\n«1. c»\n" to "BulletList(tight)[ListItem[Paragraph] ListItem[Paragraph] ListItem[Paragraph]]",
        ).forEach { (marked, outline) ->
            val source = marked.filter { it !in "«»‸" }
            assertEquals(outline, parser.parse(applySplices(source, marked.blockMove().propose(source).splices)).outline(), marked)
        }
    }

    @Test
    fun blocksRejectMovesIntoThemselvesOtherBlocksOrQuotes() {
        refusedMoves.forEach { marked ->
            assertEquals(incompatible, marked.blockMove().compile(marked.filter { it !in "«»‸" }, request), marked)
        }
    }

    @Test
    fun blockDeletionsLeaveOneBlankLineBetweenBlocks() {
        blockDeletions.forEach { (marked, expected) ->
            val source = marked.filter { it !in "«»" }
            assertEquals(expected, assertOnlyHunksChange(source, command(DeleteRange("t"), marked.block(null)).propose(source)), marked)
            DeleteRange("t").compilesLikeItsCommand(source, marked.block(null))
        }
    }

    @Test
    fun everyCommandLeavesUntouchedLinesByteIdentical() {
        val reordered = note.replace(item + done, done + item)
        val emoji = target("t", TargetKind.RANGE, note.indexOf("😀 notes"), "😀 ")
        listOf(
            command(DeleteRange("t"), emoji) to note.replace("Review 😀 notes", "Review notes"),
            command(ToggleTask("t"), target("t", TargetKind.TASK_BOX, note.indexOf("[ ]"), "[ ]")) to note.replace("- [ ]", "- [x]"),
            command(ToggleTask("t"), target("t", TargetKind.TASK_BOX, note.indexOf("[x]"), "[x]")) to note.replace("- [x]", "- [ ]"),
            command(MoveRange("t", "g"), emoji, gap("g", note.indexOf("Review"))) to note.replace("Review 😀 notes", "😀 Review notes"),
            command(MoveRange("t", "g"), target("t", TargetKind.RANGE, doneAt, done), gap("g", itemAt)) to reordered,
            command(MoveRange("t", "g"), target("t", TargetKind.RANGE, itemAt, item), gap("g", doneAt + done.length)) to reordered,
        ).forEach { (action, expected) -> assertEquals(expected, assertOnlyHunksChange(note, action.propose(note))) }
    }

    @Test
    fun moveAfterItsGapPreviewsADeletionAndAnInsertion() {
        val move = command(MoveRange("t", "g"), target("t", TargetKind.RANGE, itemAt, item), gap("g", doneAt + done.length))
        assertEquals(
            listOf(
                PreviewHunk(5, listOf(item), emptyList(), listOf(SourceBlock("Paragraph", itemAt + 2, itemAt + item.length - 2))),
                PreviewHunk(7, emptyList(), listOf(item), emptyList()),
            ),
            move.propose(note).hunks,
        )
    }

    @Test
    fun moveCleansUpItsSourceSide() {
        val move = command(MoveRange("t", "g"), target("t", TargetKind.WORD, 4, "two"), gap("g", 0))
        assertEquals(listOf(Splice(0, 0, "two "), Splice(4, 8, "")), move.propose("one two three").splices)
    }

    @Test
    fun moveRejectsGapsInsideOrAtTheEdgesOfItsCleanedRange() {
        val range = target("t", TargetKind.WORD, 4, "two")
        listOf(5, 4, 7, 8).forEach { at ->
            assertEquals(incompatible, command(MoveRange("t", "g"), range, gap("g", at)).compile("one two three", request))
        }
    }

    @Test
    fun rejectsFrontmatterTargets() {
        val property =
            target(
                "t",
                TargetKind.WORD,
                note.indexOf("Plan"),
                "Plan",
            ).copy(frontmatterTarget = FrontmatterTarget("Home.md", "base", "title"))
        val unsupported = Rejected(RejectionReason.UNSUPPORTED_TARGET)
        assertEquals(unsupported, command(DeleteRange("t"), property).compile(note, request))
        val title = target("t", TargetKind.WORD, note.indexOf("Plan"), "Plan")
        assertEquals(unsupported, command(DeleteRange("t"), title).compile(note, request))
        val closing = target("t", TargetKind.RANGE, note.indexOf("Closing"), "Closing")
        assertEquals(unsupported, command(MoveRange("t", "g"), closing, gap("g", note.indexOf("Plan"))).compile(note, request))
    }

    @Test
    fun toggleRejectsCheckboxTextOutsideATaskItem() {
        assertEquals(incompatible, command(ToggleTask("t"), target("t", TargetKind.TASK_BOX, 3, "[ ]")).compile("a `[ ]` b", request))
    }

    /** Rebuilds the result from untouched original lines and hunks, proving nothing else changed. */
    private fun assertOnlyHunksChange(
        source: String,
        proposal: Proposal,
    ): String {
        val result = applySplices(source, proposal.splices)
        val lines = source.split(Regex("(?<=\n)")).filter(String::isNotEmpty)
        val (next, rebuilt) =
            proposal.hunks.fold(0 to "") { (line, text), hunk ->
                assertEquals(lines.subList(hunk.startLine, hunk.startLine + hunk.before.size), hunk.before)
                hunk.startLine + hunk.before.size to
                    text + lines.subList(line, hunk.startLine).joinToString("") + hunk.after.joinToString("")
            }
        assertEquals(result, rebuilt + lines.drop(next).joinToString(""))
        assertEquals(sha256(result.encodeToByteArray()), proposal.resultHash)
        return result
    }

    /** Block children of this node, naming tight lists. */
    private fun Node.outline(): String =
        generateSequence(firstChild) { it.next }.filterIsInstance<Block>().joinToString(" ") { block ->
            val name = block.javaClass.simpleName + "(tight)".takeIf { (block as? ListBlock)?.isTight == true }.orEmpty()
            block.outline().let { if (it.isEmpty()) name else "$name[$it]" }
        }

    private fun ExplicitCommand.propose(source: String): Proposal {
        val recognised = assertIs<Recognised>(compile(source, request))
        assertEquals(recognitionId("request", groupId, revision), recognised.recognitionId)
        assertEquals(emptyList(), recognised.unresolvedStrokeIds)
        return assertIs<Proposal>(recognised.edits.single())
    }

    private fun Operation.inferred(
        source: String,
        vararg candidates: TargetCandidate,
    ) = compile(candidates.toList(), listOf("s1"), proposalId("request", "group", 1, 0), source, request)

    /** Asserts the inferred outcome equals the explicit command's, crediting the strokes. */
    private fun <T> T.compilesLikeItsCommand(
        source: String,
        candidate: TargetCandidate,
    ) where T : EditCommand, T : Operation {
        val explicit = command(this, candidate).compile(source, request).let { (it as? Recognised)?.edits?.single() as? Proposal ?: it }
        assertEquals((explicit as? Proposal)?.copy(strokeIds = listOf("s1")) ?: explicit, inferred(source, candidate), source)
    }

    /** The ‸ gap or «» range of this marked text as candidate "t". */
    private fun String.candidate() =
        if ('‸' in this) {
            gap("t", markAt('‸'))
        } else {
            target("t", TargetKind.RANGE, markAt('«'), filter { it !in "«»" }.substring(markAt('«'), markAt('»')))
        }

    /** The «» range of this marked text as block candidate "t". */
    private fun String.block(kind: BlockKind?) = candidate().copy(kind = TargetKind.BLOCK, blockKind = kind)

    /** Moves the «» block of this marked text to its ‸ gap. */
    private fun String.blockMove() = command(MoveRange("t", "g"), replace("‸", "").block(null), gap("g", markAt('‸')))

    /** Offset of [mark] once every mark is removed from this marked text. */
    private fun String.markAt(mark: Char) = indexOf(mark).let { at -> at - take(at).count { it in "«»‸" } }

    private fun command(
        edit: EditCommand,
        vararg candidates: TargetCandidate,
    ) = ExplicitCommand("group", 1, candidates.toList(), edit)

    private fun target(
        id: String,
        kind: TargetKind,
        start: Int,
        markdown: String,
    ) = TargetCandidate(id, "block", kind, start, start + markdown.length, markdown, emptyList())

    /** The gap in no block, which the tablet offers below the last one. */
    private fun noteEnd(source: String) = gap("t", source.length).copy(blockId = "")

    private fun gap(
        id: String,
        at: Int,
    ) = target(id, TargetKind.GAP, at, "")
}
