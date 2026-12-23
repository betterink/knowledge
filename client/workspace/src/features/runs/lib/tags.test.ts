import { describe, expect, it } from "vitest";

import { line } from "@/src/features/runs/lib/scenario.fixture";
import {
  facets,
  matches,
  parseFilter,
  runHref,
  scenarioHref,
  sections,
  steps,
  view,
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

  it("reads one of each filter and ignores unknown verdicts", () => {
    expect(parseFilter({ verdict: "NOPE", tag: ["mark:circle", "x"], group: "mark" })).toEqual({
      verdict: undefined,
      tag: "mark:circle",
      group: "mark",
    });
  });

  it("keeps the filter when opening a scenario", () => {
    expect(scenarioHref("live", "case-0")).toBe("/live/case-0");
    expect(scenarioHref("live", "case-0", { verdict: "WRONG", group: "mark" })).toBe(
      "/live/case-0?verdict=WRONG&group=mark",
    );
  });

  it("steps through the shown scenarios in section order, each once", () => {
    const both = { ...base, requestId: "both", tags: ["mark:circle", "mark:strike"] };
    const late = { ...base, requestId: "late", tags: ["mark:strike"] };
    const early = { ...base, requestId: "early", tags: ["mark:circle"] };
    const run = { name: "live", scenarios: [late, both, early, { ...plain, requestId: "plain" }] };
    const shown = view(run, { group: "mark" });
    expect(shown.map(([value, items]) => [value, items.map((item) => item.index)])).toEqual([
      ["circle", [2, 3]],
      ["strike", [1, 2]],
      ["none", [4]],
    ]);
    expect(steps(shown).map((item) => item.scenario.requestId)).toEqual([
      "both",
      "early",
      "late",
      "plain",
    ]);
    expect(steps(view(run, { tag: "mark:strike" })).map((item) => item.index)).toEqual([1, 2]);
  });
});
