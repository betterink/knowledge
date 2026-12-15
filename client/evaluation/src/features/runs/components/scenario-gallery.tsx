import type { FC } from "react";

import { ScenarioCard } from "@/src/features/runs/components/scenario-card";
import type { Run, Verdict } from "@/src/features/runs/types";
import { Label } from "@/src/shared/ui";

interface Props {
  run: Run;
  verdict?: Verdict;
}

/** Every scenario of a run as a card, optionally one verdict only. */
export const ScenarioGallery: FC<Props> = ({ run, verdict }) => {
  const shown = run.scenarios
    .map((scenario, at) => ({ scenario, index: at + 1 }))
    .filter(({ scenario }) => !verdict || scenario.verdict === verdict);
  return (
    <>
      <section className="band flex flex-col gap-3 px-8 py-7">
        <Label tone="accent">Run</Label>
        <h1 className="display display--heading">{run.name}</h1>
        <Label>
          {shown.length} of {run.scenarios.length} scenarios
          {verdict && ` / ${verdict.replace("_", " ")}`}
        </Label>
      </section>
      <section className="band grid grid-cols-[repeat(auto-fill,minmax(260px,1fr))] gap-4 border-b-0">
        {shown.map(({ scenario, index }) => (
          <ScenarioCard
            key={scenario.requestId}
            run={run.name}
            scenario={scenario}
            index={index}
          />
        ))}
      </section>
    </>
  );
};
