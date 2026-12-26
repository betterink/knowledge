import "server-only";

import type {
  PairedDevice,
  PairingCode,
  PendingPairing,
  Reply,
} from "@/src/features/devices/types";

const call = async <T>(method: string, path: string): Promise<Reply<T>> => {
  const core = process.env.CORE_ADMIN_URL ?? "http://127.0.0.1:8081";
  try {
    const response = await fetch(core + path, {
      method,
      cache: "no-store",
      signal: AbortSignal.timeout(5_000),
    });
    if (response.status === 404) return { kind: "missing" };
    if (response.status === 409) return { kind: "conflict" };
    if (!response.ok) return { kind: "unreachable" };
    const text = await response.text();
    return { kind: "ok", value: text ? JSON.parse(text) : undefined };
  } catch {
    return { kind: "unreachable" };
  }
};

export const listDevices = () => call<PairedDevice[]>("GET", "/admin/devices");

export const revokeDevice = (id: string) =>
  call<void>("DELETE", `/admin/devices?device_id=${encodeURIComponent(id)}`);

export const listRequests = () =>
  call<PendingPairing[]>("GET", "/admin/pair/requests");

export const approveRequest = (id: string) =>
  call<PairingCode>("POST", `/admin/pair/requests/${encodeURIComponent(id)}/approve`);

export const rejectRequest = (id: string) =>
  call<void>("POST", `/admin/pair/requests/${encodeURIComponent(id)}/reject`);
