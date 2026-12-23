import Link from "next/link";
import type { FC } from "react";

import {
  runHref,
  scenarioHref,
  steps,
  VerdictTag,
  type Filter,
  type Scenario,
} from "@/src/features/runs";
import { SidebarPanel } from "@/src/features/shell";
import { Label } from "@/src/shared/ui";

interface Props {
  run: string;
  shown: [string | null, { scenario: Scenario; index: number }[]][];
  total: number;
  filter: Filter;
  current: string;
}

const pad = (count: number) => String(count).padStart(2, "0");

/** Sidebar links to the gallery's scenarios, in its sections. */
export const ScenarioList: FC<Props> = ({ run, shown, total, filter, current }) => (
  <SidebarPanel title="Scenarios" index={`${pad(steps(shown).length)}/${pad(total)}`}>
    <Link href={runHref(run, filter)}>
      <Label tone="accent">Back to gallery</Label>
    </Link>
    <div className="list">
      {shown.map(([value, items]) => (
        <div key={value ?? "all"} className="flex flex-col">
          {value && (
            <Label tone="ink" className="pt-3">
              {filter.group} / {value.replaceAll("_", " ")} / {items.length}
            </Label>
          )}
          {items.map(({ scenario, index }) => (
            <Link
              key={scenario.requestId}
              href={scenarioHref(run, scenario.requestId, filter)}
              aria-current={scenario.requestId === current ? "page" : undefined}
              className="flex items-center justify-between gap-2 border-b border-rule py-2 hover:border-ink aria-[current=page]:font-semibold aria-[current=page]:text-cobalt"
            >
              <span className="flex items-baseline gap-2 text-[11px]">
                <Label tone="accent">{pad(index)}</Label>
                {scenario.family}
              </span>
              <VerdictTag verdict={scenario.verdict} bare />
            </Link>
          ))}
        </div>
      ))}
    </div>
    <Label>
      Step with <span className="key">J</span> <span className="key">K</span>
    </Label>
  </SidebarPanel>
);
