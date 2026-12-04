.pragma library

// A block's inline text as one plain string.
function plainText(block) {
    return block.inlines.map(inline => inline.text ?? "").join("")
}
