import { notFound } from "next/navigation";

import { PayloadPanel } from "@/src/features/payload";
import { HotStrokes, ReadingPanel } from "@/src/features/reading";
import {
  listRuns,
  parseFilter,
  readRun,
  RunSidebar,
  scenarioHref,
  steps,
  view,
} from "@/src/features/runs";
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
  const filter = parseFilter(await props.searchParams);
  const run = (await readRun(name)) ?? notFound();
  const scenario =
    run.scenarios.find((each) => each.requestId === requestId) ?? notFound();
  const shown = view(run, filter);
  const order = steps(shown);
  const at = order.findIndex((each) => each.scenario.requestId === requestId);
  const href = (step: number) =>
    order[step] && scenarioHref(run.name, order[step].scenario.requestId, filter);
  return (
    <AppShell
      section="evaluation"
      sidebar={
        <RunSidebar runs={await listRuns()} run={run} filter={filter}>
          <ScenarioList
            run={run.name}
            shown={shown}
            total={run.scenarios.length}
            filter={filter}
            current={requestId}
          />
        </RunSidebar>
      }
      footer={`${at + 1} of ${order.length}`}
    >
      <ScenarioHotkeys previous={href(at - 1)} next={href(at + 1)} />
      <ScenarioHeader
        run={run.name}
        scenario={scenario}
        index={run.scenarios.indexOf(scenario) + 1}
      />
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
