"use client";

import { useCallback, useState, useTransition, type FC } from "react";

import { approveRequest, rejectRequest } from "@/src/features/devices/actions";
import { IssuedCode, type Issued } from "@/src/features/devices/components/issued-code";
import type { PendingPairing, Reply } from "@/src/features/devices/types";
import { Button, Label } from "@/src/shared/ui";

interface Props {
  /** Null while Core cannot be reached; an issued code stays visible. */
  requests: (PendingPairing & { left: string })[] | null;
}

const NOTICE: Record<Reply<unknown>["kind"], string | null> = {
  ok: null,
  missing: "That request has expired. Request approval again on the tablet.",
  conflict:
    "Another code was still active, so that request was not approved. Approve it again once the other tablet has paired or its code has expired, at most 5 minutes after it was issued.",
  unreachable: "Core did not answer. Try again.",
};

/** Tablets waiting for approval, and the code of the last one approved. */
export const PairingRequests: FC<Props> = ({ requests }) => {
  const [issued, setIssued] = useState<Issued | null>(null);
  const [outcome, setOutcome] = useState<Reply<unknown>["kind"]>("ok");
  const [busy, startTransition] = useTransition();
  const close = useCallback(() => setIssued(null), []);
  const approve = (id: string, name: string) =>
    startTransition(async () => {
      const reply = await approveRequest(id);
      setOutcome(reply.kind);
      if (reply.kind === "ok") setIssued({ ...reply.value, name });
    });
  const reject = (id: string) =>
    startTransition(async () => setOutcome((await rejectRequest(id)).kind));
  if (!requests && !issued) return null;
  return (
    <section className="band flex flex-col gap-4 px-8 py-7">
      <Label tone="ink">Waiting for approval</Label>
      {NOTICE[outcome] && (
        <p role="alert" className="body text-signal">
          {NOTICE[outcome]}
        </p>
      )}
      {issued && <IssuedCode issued={issued} onClose={close} />}
      {requests?.length === 0 && <p className="body">No tablet is waiting.</p>}
      {requests && requests.length > 0 && (
        <ul className="list">
          {requests.map(({ request_id, device, left }) => (
            <li
              key={request_id}
              className="flex flex-wrap items-center gap-x-6 gap-y-3 border-b border-rule py-3.5"
            >
              <div className="flex min-w-0 flex-1 basis-64 flex-col gap-1 wrap-anywhere">
                <span className="title">{device.name}</span>
                <span className="body">{device.info}</span>
                <Label>Expires in {left}</Label>
              </div>
              <div className="flex gap-3">
                <Button
                  variant="accent"
                  disabled={busy}
                  onClick={() => approve(request_id, device.name)}
                >
                  Approve
                </Button>
                <Button disabled={busy} onClick={() => reject(request_id)}>
                  Reject
                </Button>
              </div>
            </li>
          ))}
        </ul>
      )}
    </section>
  );
};
