import type { FC } from "react";

import { ExpectedAnswer } from "@/src/features/reading/components/expected-answer";
import { ModelReading } from "@/src/features/reading/components/model-reading";
import { Verification } from "@/src/features/reading/components/verification";
import { WriterReceives } from "@/src/features/reading/components/writer-receives";
import type { Scenario } from "@/src/features/runs/types";
import { Label, Panel } from "@/src/shared/ui";

interface Props {
  scenario: Scenario;
}

/** The reading in four steps, from the model to the expected answer. */
export const ReadingPanel: FC<Props> = ({ scenario }) => {
  const { acceptable, mayAsk } = scenario.answer;
  const steps = [
    {
      title: "Model reading",
      hint: "Edits the model proposed. Several readings in one edit are alternatives.",
      body: <ModelReading scenario={scenario} />,
    },
    {
      title: "Verification",
      hint: "The deterministic check and compile of each reading.",
      body: <Verification scenario={scenario} />,
    },
    {
      title: "Writer receives",
      hint: "Each proposal as a change to the note.",
      body: <WriterReceives scenario={scenario} />,
    },
    {
      title: "Expected answer",
      hint: `${acceptable.length > 1 ? "Any one of these is correct." : "The one correct answer."} Asking is ${mayAsk ? "allowed." : "not allowed."}`,
      body: <ExpectedAnswer scenario={scenario} />,
    },
  ];
  return (
    <Panel title="How the system read it" index="03">
      <Label>Hover a reading to light its strokes on the page</Label>
      <div className="grid grid-cols-1 gap-5 md:grid-cols-2 xl:grid-cols-4">
        {steps.map((step, at) => (
          <section key={step.title} className="flex min-w-0 flex-col gap-2.5">
            <div className="flex items-center justify-between">
              <Label tone="ink">{step.title}</Label>
              <Label tone="accent">{String.fromCharCode(65 + at)}</Label>
            </div>
            <p className="body text-[11px] text-ink-3">{step.hint}</p>
            {step.body}
          </section>
        ))}
      </div>
    </Panel>
  );
};
