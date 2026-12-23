import type { FC, ReactNode } from "react";

import { ROLE_COLOR } from "@/src/features/page";
import { HotRegion } from "@/src/features/reading/components/hot-region";
import { TargetPlace } from "@/src/features/reading/components/target-place";
import { strokeRuns } from "@/src/features/reading/lib/reading";
import type { Operation, Scenario, StrokeRole } from "@/src/features/runs/types";

interface Props {
  scenario: Scenario;
  groupId: string;
  operation: Operation;
  strokes: { role?: StrokeRole; ids: string[] }[];
  tag?: ReactNode;
}

/** One operation: its target, text and the strokes that drew it. */
export const OperationRow: FC<Props> = ({
  scenario,
  groupId,
  operation,
  strokes,
  tag,
}) => (
  <HotRegion strokes={strokes.flatMap((each) => each.ids)}>
    <span className="title text-xs">{operation.kind}</span>
    {tag}
    <dl className="kv grid-cols-[58px_minmax(0,1fr)] gap-y-1">
      <dt>target</dt>
      <dd className="break-words">
        <TargetPlace
          scenario={scenario}
          groupId={groupId}
          targetId={operation.targetId}
        />
      </dd>
      {operation.text !== undefined && (
        <>
          <dt>text</dt>
          <dd className="break-words">“{operation.text}”</dd>
        </>
      )}
      <dt>strokes</dt>
      <dd>
        {strokes.map(({ role, ids }) => (
          <div key={role ?? "all"} style={{ color: role && ROLE_COLOR[role] }}>
            {role?.toLowerCase()} {strokeRuns(ids)}
          </div>
        ))}
      </dd>
    </dl>
  </HotRegion>
);
