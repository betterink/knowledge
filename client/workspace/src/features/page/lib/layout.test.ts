import { describe, expect, it } from "vitest";

import { pageExtent, printedRuns } from "@/src/features/page/lib/layout";
import { line } from "@/src/features/runs/lib/scenario.fixture";
import { parseTrace } from "@/src/features/runs/lib/traces";

describe("the page layout", () => {
  const [scenario] = parseTrace(line);

  it("prints a block's words over their bounds, then its trailing text", () => {
    expect(printedRuns(scenario)).toEqual([
      { text: "Ship Friday", x: 60, baseline: 10 + 20 * 0.79, width: 110 },
      { text: ".", x: 170, baseline: 10 + 20 * 0.79 },
    ]);
  });

  it("sizes the page to hold strokes beyond the printed column", () => {
    expect(pageExtent(scenario)).toEqual({ width: 716, height: 106 });
  });
});
