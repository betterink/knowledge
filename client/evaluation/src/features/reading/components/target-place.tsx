import type { FC } from "react";

import { pageCandidates } from "@/src/features/page/lib/layout";
import { findCandidate } from "@/src/features/runs/lib/scenario";
import type { Scenario } from "@/src/features/runs/types";

interface Props {
  scenario: Scenario;
  groupId: string;
  targetId: string;
}

const LONG = 40;

/** A target as the note text it covers, its offset and its ID. */
export const TargetPlace: FC<Props> = ({ scenario, groupId, targetId }) => {
  const target = findCandidate(scenario, groupId, targetId);
  if (!target) return <span className="text-signal">unknown {targetId}</span>;
  const before = pageCandidates(scenario).find(
    (word) => word.kind === "WORD" && word.end === target.start,
  )?.markdown;
  const text = target.markdown
    ? `“${target.markdown.length > LONG ? `${target.markdown.slice(0, LONG)}…` : target.markdown}”`
    : `gap${before ? ` after “${before}”` : ""}`;
  return (
    <>
      {text}{" "}
      <span className="text-ink-3">
        @{target.start} {target.kind} {targetId}
      </span>
    </>
  );
};
