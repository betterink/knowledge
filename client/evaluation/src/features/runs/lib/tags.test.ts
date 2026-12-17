import { describe, expect, it } from "vitest";

import { line } from "@/src/features/runs/lib/scenario.fixture";
import {
  facets,
  matches,
  runHref,
  sections,
} from "@/src/features/runs/lib/tags";
import { parseTrace } from "@/src/features/runs/lib/traces";

describe("scenario tags", () => {
  const [base] = parseTrace(line);
  const circle = { ...base, tags: ["mark:circle", "timing:late"] };
  const strike = { ...base, tags: ["mark:strike"], verdict: "WRONG" as const };
  const plain = { ...base, verdict: "CORRECT" as const };

  it("defaults to no tags on older traces", () => {
    expect(base.tags).toEqual([]);
  });

  it("counts correct and total per tag, by facet", () => {
    const correct = { ...circle, verdict: "CORRECT" as const };
    expect(facets([correct, circle, strike])).toEqual([
      [
        "mark",
        [
          { tag: "mark:circle", value: "circle", total: 2, correct: 1 },
          { tag: "mark:strike", value: "strike", total: 1, correct: 0 },
        ],
      ],
      ["timing", [{ tag: "timing:late", value: "late", total: 2, correct: 1 }]],
    ]);
  });

  it("filters by verdict and tag together", () => {
    expect(matches(strike, { tag: "mark:strike", verdict: "WRONG" })).toBe(true);
    expect(matches(strike, { tag: "mark:circle" })).toBe(false);
    expect(matches(strike, { verdict: "CORRECT" })).toBe(false);
  });

  it("sections by a facet, untagged scenarios last", () => {
    const items = [circle, strike, plain].map((scenario) => ({ scenario }));
    expect(sections(items)).toEqual([[null, items]]);
    expect(sections(items, "mark")).toEqual([
      ["circle", [items[0]]],
      ["strike", [items[1]]],
      ["none", [items[2]]],
    ]);
  });

  it("links a run with only the set filters", () => {
    expect(runHref("live")).toBe("/live");
    expect(runHref("live", { tag: "mark:circle", group: "timing" })).toBe(
      "/live?tag=mark%3Acircle&group=timing",
    );
  });
});
