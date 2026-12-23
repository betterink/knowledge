import type { Scenario, Verdict } from "@/src/features/runs/types";

const VERDICT: Record<Verdict, string> = {
  CORRECT: "The writer receives exactly one acceptable answer, with no question.",
  ASKED:
    "The writer is offered a choice that contains an acceptable answer, and asking is allowed for this case.",
  NEEDLESS_ASK:
    "The writer is offered a choice that contains the acceptable answer, but this case has one clear reading, so the question was not needed.",
  WRONG: "At least one edit the writer receives matches no acceptable answer.",
  INCOMPLETE:
    "Nothing received is wrong, but part of the expected answer is missing and its ink was left unresolved.",
  ERROR: "Recognition failed before an answer was produced.",
};

const WRONG: Record<NonNullable<Scenario["wrong"]>, string> = {
  TARGET: "right operation and text on the wrong target",
  TEXT: "right operation and target with different text",
  OPERATION: "different operation for the same strokes",
  EXTRA_EDIT: "an edit the answer does not contain",
};

const STAGE: Record<NonNullable<Scenario["stage"]>, string> = {
  MODEL: "the model's answer was already not acceptable",
  VERIFICATION:
    "the model's answer was acceptable, and verification dropped part of it",
  ERROR: "the call failed",
};

/** Why the scenario got its verdict, in sentences. */
export const verdictSummary = (scenario: Scenario): string =>
  [
    VERDICT[scenario.verdict],
    scenario.wrong &&
      `The first wrong edit differs by: ${WRONG[scenario.wrong]}.`,
    scenario.stage &&
      `Attributed to ${scenario.stage.toLowerCase()}: ${STAGE[scenario.stage]}.`,
    scenario.error,
  ]
    .filter(Boolean)
    .join(" ");
