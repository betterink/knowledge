import { describe, expect, it } from "vitest";

import {
  changedLines,
  diffSegments,
  strokeRuns,
} from "@/src/features/reading/lib/reading";

describe("reading helpers", () => {
  it("joins consecutive stroke IDs into runs", () => {
    expect(strokeRuns(["s0", "s2", "s3", "s4", "s9"])).toBe("s0, s2–s4, s9");
    expect(strokeRuns([])).toBe("");
  });

  it("cuts the source at unsorted splices and drops empty segments", () => {
    expect(
      diffSegments("Ship Friday.\n", [
        { start: 12, end: 12, text: "\n> ask Sam" },
        { start: 5, end: 11, text: "Monday" },
      ]),
    ).toEqual([
      { text: "Ship ", kind: "same" },
      { text: "Friday", kind: "removed" },
      { text: "Monday", kind: "added" },
      { text: ".", kind: "same" },
      { text: "\n> ask Sam", kind: "added" },
      { text: "\n", kind: "same" },
    ]);
  });

  it("marks the lines a result adds or changes", () => {
    expect(changedLines("a\n\nb\n", "a\n\nB\nc\n")).toEqual([
      { text: "a", changed: false },
      { text: "", changed: false },
      { text: "B", changed: true },
      { text: "c", changed: true },
    ]);
  });
});
