import { notFound } from "next/navigation";

import { PayloadPanel } from "@/src/features/payload";
import { HotStrokes, ReadingPanel } from "@/src/features/reading";
import { listRuns, readRun, RunSidebar } from "@/src/features/runs";
import {
  PagePanel,
  ScenarioHeader,
  ScenarioHotkeys,
  ScenarioList,
} from "@/src/features/scenario";
import { AppShell } from "@/src/features/shell";

export default async function ScenarioPage(
  props: PageProps<"/[run]/[scenario]">,
) {
  const { run: name, scenario: requestId } = await props.params;
  const run = (await readRun(name)) ?? notFound();
  const at = run.scenarios.findIndex((each) => each.requestId === requestId);
  const scenario = run.scenarios[at] ?? notFound();
  const href = (index: number) =>
    run.scenarios[index] && `/${run.name}/${run.scenarios[index].requestId}`;
  return (
    <AppShell
      sidebar={
        <RunSidebar runs={await listRuns()} run={run}>
          <ScenarioList run={run} current={requestId} />
        </RunSidebar>
      }
      footer={`${at + 1} of ${run.scenarios.length}`}
    >
      <ScenarioHotkeys previous={href(at - 1)} next={href(at + 1)} />
      <ScenarioHeader run={run.name} scenario={scenario} index={at + 1} />
      <HotStrokes>
        <section className="band grid grid-cols-1 items-start gap-4 xl:grid-cols-[minmax(280px,5fr)_minmax(0,8fr)]">
          <PayloadPanel scenario={scenario} />
          <PagePanel scenario={scenario} />
        </section>
        <section className="band border-b-0">
          <ReadingPanel scenario={scenario} />
        </section>
      </HotStrokes>
    </AppShell>
  );
}
