import { connection } from "next/server";

import { AutoRefresh, DeviceList, listDevices } from "@/src/features/devices";
import { AppShell, SidebarPanel } from "@/src/features/shell";
import { counted } from "@/src/shared/lib/counted";
import { Label } from "@/src/shared/ui";

export default async function DevicesPage() {
  await connection();
  const devices = await listDevices();
  return (
    <AppShell
      section="devices"
      sidebar={
        <SidebarPanel title="Pairing">
          <p className="body text-[11px]">
            Run <code>docker compose exec backend pair</code> on this host, then
            enter the code on the tablet.
          </p>
        </SidebarPanel>
      }
      footer={
        devices.kind === "ok"
          ? counted(devices.value.length, "paired device")
          : undefined
      }
    >
      <AutoRefresh />
      <section className="band flex flex-col gap-3 px-8 py-7">
        <Label tone="accent">Administration</Label>
        <h1 className="display display--heading">Devices</h1>
      </section>
      {devices.kind === "ok" ? (
        <DeviceList devices={devices.value} />
      ) : (
        <section className="band flex flex-col gap-3 border-b-0 px-8 py-7">
          <Label tone="ink">Core cannot be reached</Label>
          <p className="body">
            Check that Core is running and that <code>CORE_ADMIN_URL</code> names
            its admin port. This page keeps trying.
          </p>
        </section>
      )}
    </AppShell>
  );
}
