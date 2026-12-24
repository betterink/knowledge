package ink.knowledge.enums.vault

enum class PublicationOutcome {
    /** This call exchanged nothing. */
    UNCHANGED,

    /** The expected bytes were displaced and the candidate is live. */
    PUBLISHED,

    /** An exchange may have happened; compare the slot and note. */
    UNCERTAIN,
}
