"use client";

import { useState, type FC } from "react";

import { JsonNode } from "@/src/features/payload/components/json-node";
import type { Scenario } from "@/src/features/runs/types";
import { Button, Panel } from "@/src/shared/ui";

interface Props {
  scenario: Scenario;
}

const TABS = {
  request: {
    label: "Request",
    note: "The conversion request as the tablet posts it. Image data is shortened here; Copy gives the full JSON.",
    value: (scenario: Scenario): unknown => scenario.request,
  },
  measurements: {
    label: "Measurements",
    note: "Geometry and timing facts computed from the strokes and sent to the model as text beside the images.",
    value: (scenario: Scenario): unknown => scenario.measurements,
  },
  answer: {
    label: "Model answer",
    note: "The model's explanation as the run recorded it, and anything verification dropped.",
    value: ({ explanation, dropped }: Scenario): unknown => ({ explanation, dropped }),
  },
  outcomes: {
    label: "Outcomes",
    note: "The verified outcome stored for each ink group, as the tablet reads it.",
    value: (scenario: Scenario): unknown => scenario.outcomes,
  },
};
type Tab = keyof typeof TABS;

/** The scenario's raw records: request, measurements, answer, outcomes. */
export const PayloadPanel: FC<Props> = ({ scenario }) => {
  const [tab, setTab] = useState<Tab>("request");
  const [copied, setCopied] = useState(false);
  const value = TABS[tab].value(scenario);
  const text = typeof value === "string" ? value : JSON.stringify(value, null, 2);
  return (
    <Panel title="Raw payload" index="01" className="min-w-0">
      <div className="flex flex-wrap items-center gap-x-5 gap-y-2" role="tablist">
        {(Object.keys(TABS) as Tab[]).map((each) => (
          <button
            key={each}
            role="tab"
            aria-selected={each === tab}
            onClick={() => {
              setTab(each);
              setCopied(false);
            }}
            className="label cursor-pointer border-b border-transparent pb-0.5 aria-selected:border-ink aria-selected:text-ink"
          >
            {TABS[each].label}
          </button>
        ))}
        <Button
          className="ml-auto"
          onClick={() =>
            navigator.clipboard.writeText(text).then(() => setCopied(true))
          }
        >
          {copied ? "Copied" : "Copy"}
        </Button>
      </div>
      <div className="max-h-[560px] overflow-auto text-[11px]" key={tab}>
        {typeof value === "string" ? (
          <pre className="m-0 font-[inherit]">{value}</pre>
        ) : (
          <div className="-ml-3.5">
            <JsonNode value={value} />
          </div>
        )}
      </div>
      <p className="body text-[11px] text-ink-3">{TABS[tab].note}</p>
    </Panel>
  );
};
