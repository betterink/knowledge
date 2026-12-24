package ink.knowledge.enums.conversion

enum class ReceiptState {
    APPLIED,

    /** The note already contained the edit. */
    SATISFIED,
    CONFLICT,
    DISMISSED,
}
