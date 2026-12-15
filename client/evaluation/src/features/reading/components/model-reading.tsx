import type { FC } from "react";

import { EditBox } from "@/src/features/reading/components/edit-box";
import { MatchTag } from "@/src/features/reading/components/match-tag";
import { OperationRow } from "@/src/features/reading/components/operation-row";
import { sameOperation, strokeRuns } from "@/src/features/reading/lib/reading";
import { inkGroups, strokeRoles } from "@/src/features/runs/lib/scenario";
import type { Scenario, StrokeRole } from "@/src/features/runs/types";

interface Props {
  scenario: Scenario;
}

const ROLES: StrokeRole[] = ["CONTENT", "MARK", "ANCHOR", "CONNECTOR"];

/** The edits the model proposed, each with its alternative readings. */
export const ModelReading: FC<Props> = ({ scenario }) => {
  if (!scenario.explanation)
    return <p className="body text-signal">No answer: the call failed.</p>;
  const known = scenario.answer.acceptable
    .flatMap((answer) => answer.edits)
    .map((edit) => edit.operation);
  const roles = strokeRoles(scenario);
  const left = inkGroups(scenario)
    .flatMap((group) => group.strokes)
    .map((stroke) => stroke.id)
    .filter((id) => !roles[id]);
  return (
    <>
      {scenario.explanation.length === 0 && (
        <p className="body text-ink-3">The model proposed no edits.</p>
      )}
      {scenario.explanation.map((readings, at) => (
        <EditBox
          key={at}
          title={`Edit ${at + 1}`}
          note={readings.length > 1 ? `choice of ${readings.length}` : "one reading"}
        >
          {readings.map((reading, n) => {
            const good = known.some((op) => sameOperation(op, reading.operation));
            return (
              <OperationRow
                key={n}
                scenario={scenario}
                groupId={reading.groupId}
                operation={reading.operation}
                strokes={ROLES.map((role) => ({
                  role,
                  ids: Object.keys(reading.strokes).filter(
                    (id) => reading.strokes[id] === role,
                  ),
                })).filter((each) => each.ids.length)}
                tag={
                  <MatchTag good={good}>
                    {good ? "in an acceptable answer" : "in no acceptable answer"}
                  </MatchTag>
                }
              />
            );
          })}
        </EditBox>
      ))}
      {left.length > 0 && (
        <p className="body text-[11px] text-ink-3">
          Strokes given no role, left as ink: {strokeRuns(left)}
        </p>
      )}
    </>
  );
};
