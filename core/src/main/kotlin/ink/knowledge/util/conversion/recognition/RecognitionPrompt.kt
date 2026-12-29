package ink.knowledge.util.conversion.recognition

import ink.knowledge.models.ApiJson
import ink.knowledge.models.ai.Part
import ink.knowledge.models.ai.Prompt
import ink.knowledge.models.conversion.InkGroup
import ink.knowledge.models.conversion.Operation
import ink.knowledge.models.conversion.recognition.ProposedOperation
import ink.knowledge.models.ink.PngImage
import ink.knowledge.models.ink.Stroke
import ink.knowledge.models.page.TargetCandidate
import ink.knowledge.util.conversion.ink.fixed
import ink.knowledge.util.conversion.ink.measureInk
import ink.knowledge.util.conversion.ink.toPromptText
import ink.knowledge.util.conversion.proposal.targetKinds
import kotlinx.serialization.json.Json
import kotlinx.serialization.json.encodeToJsonElement
import kotlinx.serialization.json.jsonObject
import kotlinx.serialization.json.jsonPrimitive
import java.util.Base64

/** Asks for one joint recognition of every ink group against the note [source]. */
internal fun recognitionPrompt(
    groups: List<InkGroup>,
    source: String,
) = Prompt(
    listOf(Part.Text("Note source:\n$source")) +
        groups.flatMap { it.parts() } +
        Part.Text("Measurements:\n${measureInk(groups).toPromptText()}"),
    system,
)

private fun InkGroup.parts(): List<Part> =
    listOf(
        Part.Text(
            (
                listOf(
                    "Group $groupId",
                    "crop region=${capture.region.run { listOf(x, y, width, height) }.joinToString(",") { it.fixed() }} " +
                        "pixels_per_unit=${capture.pixelsPerUnit.fixed()}",
                    "candidates:",
                ) + candidates.map { it.line() } + "page crop, then ink crop:"
            ).joinToString("\n"),
        ),
        capture.pageCrop.part(),
        capture.inkCrop.part(),
        Part.Text("strokes of group $groupId: ${strokes.joinToString(" ", transform = Stroke::id)}"),
    )

private fun TargetCandidate.line() =
    (
        listOfNotNull(id, "$kind", place(), "$start..$end", Json.encodeToString(markdown)) +
            bounds.map { box -> "box=${listOf(box.x, box.y, box.width, box.height).joinToString(",") { it.fixed() }}" }
    ).joinToString(" ")

private fun TargetCandidate.place() = if (blockId.isEmpty()) "at the end of the note" else blockKind?.let { "in $it" }

private fun PngImage.part() = Part.Image(Base64.getDecoder().decode(pngBase64), "image/png")

/** One line per operation: its name, target kinds and text. */
private val vocabulary =
    ProposedOperation.entries.joinToString("\n") { entry ->
        val operation = entry.build("", "")
        val fields = ApiJson.encodeToJsonElement<Operation>(operation).jsonObject
        "${fields.getValue("kind").jsonPrimitive.content}: target kind ${targetKinds.getValue(operation::class).joinToString(" or ")}; " +
            if ("text" in fields) "takes text" else "takes no text"
    }

private val system =
    """
You read handwritten ink that a writer drew over a rendered Markdown note, and explain what the writer meant as edits to the note.

# Input

1. The note source in Markdown.
2. Every ink group of this request. A group is ink the tablet clustered together. The writer may have meant one edit by it, several edits, part of an edit that continues in another group, or no edit at all. Each group comes with:
   - its crop region in content units and the crop scale;
   - its candidates, the places in the note this ink could refer to, one per line: ID, kind, "in" and the type of its block when known, "at the end of the note" when it lies in no block, start..end, source slice, bounding boxes. start and end are UTF-16 offsets into the note source. Each box is x,y,width,height in content units with y pointing down;
   - two images of the crop region: the page as rendered, then the ink alone;
   - its stroke IDs.
3. Measurements of the strokes against the candidates and against each other.

# Answer

Answer with a list of edits and a list of unsupported requests. Either list may be empty.

Each edit holds one or more readings. A reading is one operation on one candidate, together with the strokes that express it:
- operation: one of the operations below.
- groupId: the group whose candidate list holds targetId.
- targetId: the ID of a candidate of that group.
- text: the handwritten text, on one line, when the operation takes text, otherwise the empty string.
- strokes: every stroke that belongs to this edit, each with its role.

An unsupported request is a change to the note that the writer asks for and none of the operations below makes:
- description: the change the writer wants, in a few words of your own.
- words: the words of the note it concerns, copied from the note source. Empty when it concerns none.
- strokeIds: every stroke that asks for it. These strokes stay on the page as ink.

# Operations

Each operation accepts only candidates of the listed kinds:
$vocabulary

What each operation does to the note:
- insert_text adds the text inline at the gap.
- replace_range puts the text in place of the target.
- wrap_range highlights the target.
- add_comment highlights the target and attaches the text to it as a footnote. A block target is not highlighted.
- footnote adds a footnote reference after the target, with the text as its definition.
- insert_block adds the text as a new block at the gap, such as a new paragraph or list item. Use it for new writing in empty space, however far below the note it is. A gap marked "at the end of the note" starts a new paragraph after everything else. When the writing continues a list, choose the gap at the end of the last item instead.
- delete_range removes the target.
- toggle_task checks or unchecks the task box.

# Stroke roles

- CONTENT: handwriting that spells the text of the edit.
- MARK: a stroke drawn on the target itself to act on it.
- ANCHOR: a stroke that only points at the place where an edit applies.
- CONNECTOR: a stroke that links other strokes of the same edit to each other or to its place.

# Rules

1. Use only group IDs, candidate IDs and stroke IDs that are given. Never invent or alter an ID.
2. Copy handwriting verbatim. Never correct, complete, translate or reformat it.
3. An edit may use strokes from several groups. Name the group that holds the target candidate in groupId.
4. Several independent edits are allowed, within one group and across groups. Give each its own edit.
5. Give more than one reading for an edit only when the writer's intent is genuinely unclear between them. Otherwise give exactly one reading.
6. A stroke that only points at a place is an ANCHOR of the edit it serves. It produces no edit of its own.
7. Writing the writer added is meant for the note, even when it marks nothing that is already there. Turn all of it into edits, in reading order. Each new paragraph, heading or list item is its own edit, also when they share a gap. When a sentence runs on over several lines, they are one paragraph: join them with a space, not a line break. Lines that each stand alone, such as the items of a list, are separate edits. One sentence can span several groups; it is still one edit.
8. When strokes ask for a change that none of the operations makes, report an unsupported request. Never give the closest operation instead, and never use those strokes in an edit.
9. Leave out strokes that ask for nothing, such as a drawing, and writing you cannot read. They stay on the page as ink and are not unsupported requests.
10. The measurements are facts, not conclusions. They say where and when strokes were drawn, not what they mean.
11. Judge intent from what the resulting note would say in context, not from the shape of a mark alone. Writers mark up text in different ways; prefer the reading whose result makes sense in the note.
    """.trimIndent()
