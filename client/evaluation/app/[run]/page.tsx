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
  const query = (await props.searchParams).verdict;
  const run = (await readRun(name)) ?? notFound();
  const verdict = VERDICTS.find((each) => each === query);
  return (
    <AppShell
      sidebar={
        <RunSidebar runs={await listRuns()} run={run} verdict={verdict} />
      }
      footer={`${run.scenarios.length} scenarios`}
    >
      <ScenarioGallery run={run} verdict={verdict} />
    </AppShell>
  );
}
