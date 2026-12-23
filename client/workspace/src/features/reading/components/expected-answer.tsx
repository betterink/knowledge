import type { FC } from "react";

import { EditBox } from "@/src/features/reading/components/edit-box";
import { HotRegion } from "@/src/features/reading/components/hot-region";
import { OperationRow } from "@/src/features/reading/components/operation-row";
import { changedLines, strokeRuns } from "@/src/features/reading/lib/reading";
import type { Scenario } from "@/src/features/runs/types";
import { counted } from "@/src/shared/lib/counted";

interface Props {
  scenario: Scenario;
}

/** Each acceptable answer: its edits and the note they produce. */
export const ExpectedAnswer: FC<Props> = ({ scenario }) =>
  scenario.answer.acceptable.map((answer, at, all) => (
    <EditBox
      key={at}
      title={all.length > 1 ? `Answer ${at + 1}` : "Answer"}
      note={answer.edits.length ? counted(answer.edits.length, "edit") : "no edit"}
    >
      {answer.edits.map((edit, n) => (
        <OperationRow
          key={n}
          scenario={scenario}
          groupId={edit.groupId}
          operation={edit.operation}
          strokes={[{ ids: edit.strokeIds }]}
        />
      ))}
      <HotRegion strokes={answer.unresolvedStrokeIds}>
        {answer.unresolvedStrokeIds.length > 0 && (
          <span className="text-[11px] text-ink-3">
            Left as ink: {strokeRuns(answer.unresolvedStrokeIds)}
          </span>
        )}
        <div className="border-l border-border py-0.5 pl-2.5 text-[11px] break-words whitespace-pre-wrap text-ink-2">
          {changedLines(scenario.source, answer.markdown).map((line, n) => (
            <div key={n} className={line.changed ? "bg-cobalt-tint text-ink" : undefined}>
              {line.text || " "}
            </div>
          ))}
        </div>
      </HotRegion>
    </EditBox>
  ));
