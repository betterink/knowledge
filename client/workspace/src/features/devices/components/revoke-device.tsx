"use client";

import { useState, useTransition, type FC } from "react";

import { revokeDevice } from "@/src/features/devices/actions";
import { Button } from "@/src/shared/ui";

interface Props {
  id: string;
}

/** Revokes a device after a second, explicit step. */
export const RevokeDevice: FC<Props> = ({ id }) => {
  const [step, setStep] = useState<"idle" | "asking" | "failed">("idle");
  const [busy, startTransition] = useTransition();
  return (
    <div className="flex flex-wrap items-center gap-3">
      {step !== "idle" && (
        <>
          <span role="status" className="body">
            {step === "failed"
              ? "The server did not answer. Try again."
              : "It disconnects now and must pair again."}
          </span>
          <Button
            variant="accent"
            disabled={busy}
            onClick={() =>
              startTransition(async () => {
                if (!(await revokeDevice(id))) setStep("failed");
              })
            }
          >
            Confirm revoke
          </Button>
        </>
      )}
      <Button
        disabled={busy}
        onClick={() => setStep(step === "idle" ? "asking" : "idle")}
      >
        {step === "idle" ? "Revoke" : "Cancel"}
      </Button>
    </div>
  );
};
