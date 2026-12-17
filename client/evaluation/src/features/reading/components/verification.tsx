import type { FC } from "react";

import { MatchTag } from "@/src/features/reading/components/match-tag";
import { strokeRuns } from "@/src/features/reading/lib/reading";
import type { GroupOutcome, Scenario } from "@/src/features/runs/types";
import { Label } from "@/src/shared/ui";

interface Props {
  scenario: Scenario;
}

const described = (outcome: GroupOutcome): string => {
  switch (outcome.kind) {
    case "recognised":
      return [
        `recognised: ${outcome.edits.map((edit) => (edit.kind === "ambiguous" ? `a choice of ${edit.choices.length}` : "one proposal")).join(", ")}`,
        ...(outcome.unresolvedStrokeIds.length
          ? [`unresolved ${strokeRuns(outcome.unresolvedStrokeIds)}`]
          : []),
      ].join("; ");
    case "merged":
      return `merged: its strokes joined an edit carried by ${outcome.groupId}`;
    case "unresolved":
      return `unresolved: ${strokeRuns(outcome.strokeIds)} stay on the page as ink`;
    case "rejected":
      return `rejected: ${outcome.reason}`;
  }
};

/** What the deterministic check dropped, and each group's outcome. */
export const Verification: FC<Props> = ({ scenario }) => {
  const readings = (scenario.explanation ?? []).flat().length;
  return (
    <>
      {scenario.dropped.length === 0 && (
        <MatchTag good>
          {readings
            ? `${readings} of ${readings} readings compiled`
            : "nothing to verify"}
        </MatchTag>
      )}
      {scenario.dropped.map((drop, at) => (
        <MatchTag key={at} good={false}>
          {`dropped edit ${drop.edit + 1}${drop.reading === null ? "" : ` reading ${drop.reading + 1}`}: ${drop.reason}${drop.rejection ? ` (${drop.rejection})` : ""}`}
        </MatchTag>
      ))}
      <div className="section-header pt-1.5">
        <Label tone="ink">Outcome per ink group</Label>
        <span className="rule" />
      </div>
      {Object.entries(scenario.outcomes).map(([groupId, outcome]) => (
        <div key={groupId} className="text-[11px]">
          <Label tone="accent" as="div">
            {groupId}
          </Label>
          {described(outcome)}
        </div>
      ))}
    </>
  );
};
