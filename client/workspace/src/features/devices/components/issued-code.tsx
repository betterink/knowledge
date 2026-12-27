"use client";

import { useEffect, useState, type FC } from "react";

import { grouped, timeLeft } from "@/src/features/devices/lib/format";
import type { PairingCode } from "@/src/features/devices/types";
import { Button, Label, Panel } from "@/src/shared/ui";

export type Issued = PairingCode & { name: string };

interface Props {
  issued: Issued;
  onClose: () => void;
}

/** An approved tablet's code beside the fingerprint; closes when it expires. */
export const IssuedCode: FC<Props> = ({ issued, onClose }) => {
  const [now, setNow] = useState(Date.now);
  useEffect(() => {
    const timer = setInterval(() => {
      if (Date.now() < issued.expires_at) setNow(Date.now());
      else onClose();
    }, 1_000);
    return () => clearInterval(timer);
  }, [issued, onClose]);
  return (
    <Panel
      ink
      title="Pairing code"
      index={`Expires in ${timeLeft(issued.expires_at, now)}`}
    >
      <p className="body wrap-anywhere">
        For <strong>{issued.name}</strong>
      </p>
      <div className="flex flex-wrap gap-x-12 gap-y-5">
        <div className="flex flex-col gap-2">
          <Label>1. Compare the fingerprint</Label>
          <span className="text-xl font-semibold">{grouped(issued.fingerprint)}</span>
        </div>
        <div className="flex flex-col gap-2">
          <Label>2. Type the code on the tablet</Label>
          <span className="text-3xl font-semibold tracking-widest">{issued.code}</span>
        </div>
      </div>
      <p className="body">
        The tablet must show the same fingerprint before you type the code. If it
        differs, another server is answering, so do not type it. A dismissed code
        cannot be shown again.
      </p>
      <Button className="self-start" onClick={onClose}>
        Dismiss
      </Button>
    </Panel>
  );
};
