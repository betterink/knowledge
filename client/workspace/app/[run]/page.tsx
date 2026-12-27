import { notFound } from "next/navigation";

import {
  listRuns,
  readRun,
  RunSidebar,
  parseFilter,
  ScenarioGallery,
} from "@/src/features/runs";
import { AppShell } from "@/src/features/shell";

export default async function RunPage(props: PageProps<"/[run]">) {
  const { run: name } = await props.params;
  const filter = parseFilter(await props.searchParams);
  const run = (await readRun(name)) ?? notFound();
  return (
    <AppShell
      section="evaluation"
      sidebar={
        <RunSidebar runs={await listRuns()} run={run} filter={filter} />
      }
      footer={`${run.scenarios.length} scenarios`}
    >
      <ScenarioGallery run={run} filter={filter} />
    </AppShell>
  );
}
