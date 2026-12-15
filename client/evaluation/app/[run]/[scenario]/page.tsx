import { notFound } from "next/navigation";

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
      <ScenarioHeader scenario={scenario} index={at + 1} />
      <section className="band border-b-0">
        <PagePanel scenario={scenario} />
      </section>
    </AppShell>
  );
}
