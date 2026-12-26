import { describe, expect, it } from "vitest";

import { ago } from "@/src/features/devices/lib/format";

describe("the time since a device was active", () => {
  it("uses the largest whole unit", () => {
    const now = Date.UTC(2026, 11, 26);
    expect(
      [59_999, 60_000, 3_599_999, 7_200_000, 86_400_000 * 40].map((since) => ago(now - since, now)),
    ).toEqual(["just now", "1 minute ago", "59 minutes ago", "2 hours ago", "40 days ago"]);
  });
});
