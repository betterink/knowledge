import type { FC } from "react";

import { EditBox } from "@/src/features/reading/components/edit-box";
import { HotRegion } from "@/src/features/reading/components/hot-region";
import { SpliceDiff } from "@/src/features/reading/components/splice-diff";
import type { Scenario } from "@/src/features/runs/types";

interface Props {
  scenario: Scenario;
}

/** Every proposal the writer is shown, as a change to the note. */
export const WriterReceives: FC<Props> = ({ scenario }) => {
  const edits = Object.values(scenario.outcomes).flatMap((outcome) =>
    outcome.kind === "explained" ? outcome.edits : [],
  );
  if (edits.length === 0)
    return (
      <p className="body text-ink-3">
        No proposal. The ink stays on the page unchanged.
      </p>
    );
  return edits.map((edit, at) => (
    <EditBox
      key={at}
      title={`Edit ${at + 1}`}
      note={edit.kind === "ambiguous" ? "writer must choose" : "one proposal to confirm"}
    >
      {(edit.kind === "ambiguous"
        ? edit.choices
        : [{ label: undefined, proposal: edit }]
      ).map(({ label, proposal }, n) => (
        <HotRegion key={proposal.proposalId} strokes={proposal.strokeIds}>
          {label && (
            <span className="title text-xs">
              {String.fromCharCode(65 + n)}. {label}
            </span>
          )}
          <SpliceDiff source={scenario.source} splices={proposal.splices} />
        </HotRegion>
      ))}
    </EditBox>
  ));
};
