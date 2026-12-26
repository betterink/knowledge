import type { FC } from "react";

import { RevokeDevice } from "@/src/features/devices/components/revoke-device";
import { ago } from "@/src/features/devices/lib/format";
import type { PairedDevice } from "@/src/features/devices/types";
import { Label } from "@/src/shared/ui";

interface Props {
  devices: PairedDevice[];
}

/** Every paired device with its activity; revokes one. */
export const DeviceList: FC<Props> = ({ devices }) => (
  <section className="band flex flex-col gap-4 border-b-0 px-8 py-7">
    <Label tone="ink">Paired devices</Label>
    {devices.length === 0 ? (
      <p className="body">No device is paired yet.</p>
    ) : (
      <ul className="list">
        {devices.map((device) => (
          <li
            key={device.device_id}
            className="flex flex-wrap items-center gap-x-6 gap-y-3 border-b border-rule py-3.5"
          >
            <div className="flex min-w-0 flex-1 basis-64 flex-col gap-1">
              <span className="title wrap-anywhere">{device.name}</span>
              <div className="flex flex-wrap gap-x-5 gap-y-1">
                <Label>Paired {ago(device.paired_at)}</Label>
                <Label>Last activity {ago(device.last_seen)}</Label>
              </div>
            </div>
            <RevokeDevice id={device.device_id} />
          </li>
        ))}
      </ul>
    )}
  </section>
);
