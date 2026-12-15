import type { FC } from "react";

import { VerdictTag } from "@/src/features/runs";
import { inkGroups } from "@/src/features/runs/lib/scenario";
import type { Scenario } from "@/src/features/runs/types";
import { verdictSummary } from "@/src/features/scenario/lib/verdict";
import { counted } from "@/src/shared/lib/counted";
import { Label } from "@/src/shared/ui";

interface Props {
  scenario: Scenario;
  index: number;
}

/** The scenario's name, verdict and the reason for it. */
export const ScenarioHeader: FC<Props> = ({ scenario, index }) => {
  const groups = inkGroups(scenario);
  const strokes = groups.flatMap((group) => group.strokes).length;
  return (
    <section className="band flex flex-col gap-3.5 px-8 py-7">
      <div className="flex flex-wrap items-center gap-x-5 gap-y-2">
        <Label tone="accent">
          {String(index).padStart(2, "0")} / Scenario
        </Label>
        <VerdictTag verdict={scenario.verdict} />
        <Label>{scenario.requestId}</Label>
      </div>
      <h1 className="display display--heading">
        {scenario.family.replaceAll("-", " ")}
      </h1>
      <p className="body max-w-[92ch]">{verdictSummary(scenario)}</p>
      <div className="flex flex-wrap gap-x-5 gap-y-2">
        <Label>{counted(groups.length, "ink group")}</Label>
        <Label>{counted(strokes, "stroke")}</Label>
        <Label>{scenario.latencyMs} ms</Label>
      </div>
    </section>
  );
};
