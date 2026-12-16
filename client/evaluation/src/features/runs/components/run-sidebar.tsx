import Link from "next/link";
import type { FC, ReactNode } from "react";

import { VerdictTag } from "@/src/features/runs/components/verdict-tag";
import { VERDICTS, type Run, type Verdict } from "@/src/features/runs/types";
import { SidebarPanel } from "@/src/features/shell";
import { KeyValue, Label } from "@/src/shared/ui";

interface Props {
  runs: string[];
  run: Run;
  verdict?: Verdict;
  children?: ReactNode;
}

const pad = (count: number) => String(count).padStart(2, "0");

/** Run picker, run figures and verdict filters. */
export const RunSidebar: FC<Props> = ({ runs, run, verdict, children }) => {
  const count = (of: Verdict) =>
    run.scenarios.filter((scenario) => scenario.verdict === of).length;
  const meanMs = Math.round(
    run.scenarios.reduce((sum, s) => sum + s.latencyMs, 0) /
      Math.max(run.scenarios.length, 1),
  );
  return (
    <>
      <SidebarPanel title="Runs" index={pad(runs.length)}>
        <div className="flex flex-col gap-2">
          {runs.map((name) => (
            <Link key={name} href={`/${name}`} className="flex justify-between">
              <span className="body text-ink">{name}</span>
              {name === run.name && <Label tone="accent">Open</Label>}
            </Link>
          ))}
        </div>
      </SidebarPanel>
      <SidebarPanel title="Run">
        <KeyValue
          rows={[
            { key: "Cases", value: run.scenarios.length },
            { key: "Correct", value: count("CORRECT") },
            { key: "Mean", value: `${meanMs} ms` },
          ]}
        />
      </SidebarPanel>
      <SidebarPanel title="Verdicts">
        <div className="flex flex-col gap-2">
          <Link href={`/${run.name}`} className="flex justify-between">
            <Label tone={verdict ? "muted" : "accent"}>All</Label>
            <Label>{pad(run.scenarios.length)}</Label>
          </Link>
          {VERDICTS.filter((each) => count(each) > 0).map((each) => (
            <Link
              key={each}
              href={`/${run.name}?verdict=${each}`}
              aria-current={each === verdict}
              className="flex justify-between"
            >
              <VerdictTag verdict={each} />
              <Label tone={each === verdict ? "accent" : "muted"}>
                {pad(count(each))}
              </Label>
            </Link>
          ))}
        </div>
      </SidebarPanel>
      {children}
    </>
  );
};
