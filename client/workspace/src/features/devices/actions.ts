"use server";

import { refresh } from "next/cache";

import * as admin from "@/src/features/devices/lib/admin";

/** Revokes a device; false when Core did not answer. */
export async function revokeDevice(id: string): Promise<boolean> {
  const { kind } = await admin.revokeDevice(id);
  refresh();
  return kind !== "unreachable";
}
