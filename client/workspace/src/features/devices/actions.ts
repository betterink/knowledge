"use server";

import { refresh } from "next/cache";

import * as admin from "@/src/features/devices/lib/admin";
import type { PairingCode, Reply } from "@/src/features/devices/types";

/** Revokes a device; false when Core did not answer. */
export async function revokeDevice(id: string): Promise<boolean> {
  const { kind } = await admin.revokeDevice(id);
  refresh();
  return kind !== "unreachable";
}

/** Approves a request; its code is only ever in this reply. */
export async function approveRequest(id: string): Promise<Reply<PairingCode>> {
  const reply = await admin.approveRequest(id);
  refresh();
  return reply;
}

export async function rejectRequest(id: string): Promise<Reply<void>> {
  const reply = await admin.rejectRequest(id);
  refresh();
  return reply;
}
