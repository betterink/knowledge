import { describe, expect, it } from "vitest";

import { ago, grouped, timeLeft } from "@/src/features/devices/lib/format";

describe("the time since a device was active", () => {
  it("uses the largest whole unit", () => {
    const now = Date.UTC(2026, 11, 26);
    expect(
      [59_999, 60_000, 3_599_999, 7_200_000, 86_400_000 * 40].map((since) => ago(now - since, now)),
    ).toEqual(["just now", "1 minute ago", "59 minutes ago", "2 hours ago", "40 days ago"]);
  });
});

describe("the time left on a code", () => {
  it("counts whole seconds down to zero", () => {
    expect([300_000, 65_000, 9_001, 0, -5_000].map((left) => timeLeft(left, 0))).toEqual([
      "5:00", "1:05", "0:10", "0:00", "0:00",
    ]);
  });
});

describe("a fingerprint", () => {
  it("is grouped as the tablet groups it", () => {
    expect(grouped("c30112e7ca49095c")).toBe("c301 12e7 ca49 095c");
  });
});
