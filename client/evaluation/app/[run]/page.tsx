import { notFound } from "next/navigation";

import {
  listRuns,
  readRun,
  RunSidebar,
  ScenarioGallery,
  VERDICTS,
} from "@/src/features/runs";
import { AppShell } from "@/src/features/shell";

export default async function RunPage(props: PageProps<"/[run]">) {
  const { run: name } = await props.params;
  const query = await props.searchParams;
  const run = (await readRun(name)) ?? notFound();
  const filter = {
    verdict: VERDICTS.find((each) => each === query.verdict),
    tag: [query.tag].flat()[0],
    group: [query.group].flat()[0],
  };
  return (
    <AppShell
      sidebar={
        <RunSidebar runs={await listRuns()} run={run} filter={filter} />
      }
      footer={`${run.scenarios.length} scenarios`}
    >
      <ScenarioGallery run={run} filter={filter} />
    </AppShell>
  );
}
