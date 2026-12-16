import Link from "next/link";
import type { FC } from "react";

import { InkPage } from "@/src/features/page/components/ink-page";
import { VerdictTag } from "@/src/features/runs/components/verdict-tag";
import { inkGroups } from "@/src/features/runs/lib/scenario";
import type { Scenario } from "@/src/features/runs/types";
import { Label } from "@/src/shared/ui";

interface Props {
  run: string;
  scenario: Scenario;
  index: number;
}

/** One scenario as its page drawing, family and verdict; opens it. */
export const ScenarioCard: FC<Props> = ({ run, scenario, index }) => {
  const strokes = inkGroups(scenario).flatMap((group) => group.strokes).length;
  return (
    <Link href={`/${run}/${scenario.requestId}`} className="card">
      <div className="card__media graph h-auto">
        <InkPage scenario={scenario} />
        <Label tone="accent" className="card__index">
          {String(index).padStart(2, "0")}
        </Label>
      </div>
      <div className="card__body">
        <span className="title">{scenario.family}</span>
        <VerdictTag verdict={scenario.verdict} />
        <Label>
          {strokes} strokes / {scenario.latencyMs} ms
        </Label>
      </div>
    </Link>
  );
};
