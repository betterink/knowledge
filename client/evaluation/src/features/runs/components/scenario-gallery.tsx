import type { FC } from "react";

import { ScenarioCard } from "@/src/features/runs/components/scenario-card";
import {
  matches,
  sections,
  type Filter,
} from "@/src/features/runs/lib/tags";
import type { Run } from "@/src/features/runs/types";
import { Label } from "@/src/shared/ui";

interface Props {
  run: Run;
  filter: Filter;
}

/** A run's scenarios as cards, filtered and sectioned by facet. */
export const ScenarioGallery: FC<Props> = ({ run, filter }) => {
  const shown = run.scenarios
    .map((scenario, at) => ({ scenario, index: at + 1 }))
    .filter(({ scenario }) => matches(scenario, filter));
  const { verdict, tag, group } = filter;
  return (
    <>
      <section className="band flex flex-col gap-3 px-8 py-7">
        <Label tone="accent">Run</Label>
        <h1 className="display display--heading">{run.name}</h1>
        <Label>
          {shown.length} of {run.scenarios.length} scenarios
          {verdict && ` / ${verdict.replace("_", " ")}`}
          {tag && ` / ${tag.replaceAll("_", " ")}`}
        </Label>
      </section>
      {sections(shown, group).map(([value, items]) => (
        <section key={value ?? "all"} className="band flex flex-col gap-4 last:border-b-0">
          {value && (
            <Label tone="ink">
              {group} / {value.replaceAll("_", " ")} / {items.length}
            </Label>
          )}
          <div className="grid grid-cols-[repeat(auto-fill,minmax(260px,1fr))] gap-4">
            {items.map(({ scenario, index }) => (
              <ScenarioCard
                key={scenario.requestId}
                run={run.name}
                scenario={scenario}
                index={index}
              />
            ))}
          </div>
        </section>
      ))}
    </>
  );
};
