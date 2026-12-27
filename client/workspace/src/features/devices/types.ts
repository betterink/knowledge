export interface PairedDevice {
  device_id: string;
  name: string;
  paired_at: number;
  last_seen: number;
}

export interface PendingPairing {
  request_id: string;
  expires_at: number;
  device: { name: string; info: string };
}

export interface PairingCode {
  code: string;
  fingerprint: string;
  expires_at: number;
}

/** What Core made of an admin call. */
export type Reply<T> =
  | { kind: "ok"; value: T }
  | { kind: "missing" }
  | { kind: "conflict" }
  | { kind: "unreachable" };
