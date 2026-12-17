import Link from "next/link";
import type { FC } from "react";

import { VerdictTag, type Run } from "@/src/features/runs";
import { SidebarPanel } from "@/src/features/shell";
import { Label } from "@/src/shared/ui";

interface Props {
  run: Run;
  current: string;
}

const pad = (count: number) => String(count).padStart(2, "0");

/** Sidebar links to every scenario of the run. */
export const ScenarioList: FC<Props> = ({ run, current }) => (
  <SidebarPanel title="Scenarios" index={pad(run.scenarios.length)}>
    <div className="list">
      {run.scenarios.map((scenario, at) => (
        <Link
          key={scenario.requestId}
          href={`/${run.name}/${scenario.requestId}`}
          aria-current={scenario.requestId === current ? "page" : undefined}
          className="flex items-center justify-between gap-2 border-b border-rule py-2 hover:border-ink aria-[current=page]:font-semibold aria-[current=page]:text-cobalt"
        >
          <span className="flex items-baseline gap-2 text-[11px]">
            <Label tone="accent">{pad(at + 1)}</Label>
            {scenario.family}
          </span>
          <VerdictTag verdict={scenario.verdict} bare />
        </Link>
      ))}
    </div>
    <Label>
      Step with <span className="key">J</span> <span className="key">K</span>
    </Label>
  </SidebarPanel>
);
