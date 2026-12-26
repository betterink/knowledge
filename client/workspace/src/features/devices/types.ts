export interface PairedDevice {
  device_id: string;
  name: string;
  paired_at: number;
  last_seen: number;
}

/** What Core made of an admin call. */
export type Reply<T> =
  | { kind: "ok"; value: T }
  | { kind: "missing" }
  | { kind: "unreachable" };
