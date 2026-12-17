import { redirect } from "next/navigation";

import { listRuns } from "@/src/features/runs";
import { AppShell, SidebarPanel } from "@/src/features/shell";
import { Label } from "@/src/shared/ui";

export default async function HomePage() {
  const [first] = await listRuns();
  if (first) redirect(`/${first}`);
  return (
    <AppShell
      sidebar={
        <SidebarPanel title="Runs" index="00">
          <span className="body text-[11px]">No runs found.</span>
        </SidebarPanel>
      }
    >
      <section className="band flex flex-col gap-3 border-b-0 px-8 py-7">
        <Label tone="accent">Runs</Label>
        <h1 className="display display--heading">No evaluation runs yet</h1>
        <p className="body">
          Run <code>just evaluate-recognition</code> from the repository root, then
          reload.
        </p>
      </section>
    </AppShell>
  );
}
