import type {
  Candidate,
  InkGroup,
  Scenario,
  StrokeRole,
} from "@/src/features/runs/types";

export const inkGroups = (scenario: Scenario): InkGroup[] =>
  scenario.request.actions.filter((action) => action.kind === "ink_group");

/** The role the model gave each stroke; strokes it left out are absent. */
export const strokeRoles = (scenario: Scenario): Record<string, StrokeRole> =>
  Object.fromEntries(
    (scenario.explanation ?? [])
      .flat()
      .flatMap((reading) => Object.entries(reading.strokes))
      .reverse(),
  );

export const findCandidate = (
  scenario: Scenario,
  groupId: string,
  id: string,
): Candidate | undefined =>
  inkGroups(scenario)
    .find((group) => group.groupId === groupId)
    ?.candidates.find((candidate) => candidate.id === id);

const unique = (candidates: (Candidate | undefined)[]): Candidate[] => [
  ...new Set(candidates.filter((candidate) => candidate !== undefined)),
];

/** Candidates the model's readings point at. */
export const modelTargets = (scenario: Scenario): Candidate[] =>
  unique(
    (scenario.explanation ?? [])
      .flat()
      .map((r) => findCandidate(scenario, r.groupId, r.operation.targetId)),
  );

/** Candidates any acceptable answer points at. */
export const expectedTargets = (scenario: Scenario): Candidate[] =>
  unique(
    scenario.answer.acceptable
      .flatMap((answer) => answer.edits)
      .map((e) => findCandidate(scenario, e.groupId, e.operation.targetId)),
  );
