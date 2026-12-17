import { describe, expect, it } from "vitest";

import {
  expectedTargets,
  modelTargets,
  strokeRoles,
} from "@/src/features/runs/lib/scenario";
import { line } from "@/src/features/runs/lib/scenario.fixture";
import { parseTrace } from "@/src/features/runs/lib/traces";

describe("a trace record", () => {
  const [scenario] = parseTrace(`${line}\n\n`);

  it("parses one scenario per non-empty line", () => {
    expect(parseTrace(`${line}\n${line}\n`)).toHaveLength(2);
  });

  it("keeps the first role the model gave a stroke", () => {
    expect(strokeRoles(scenario)).toEqual({ s0: "MARK" });
  });

  it("names each target once", () => {
    expect(modelTargets(scenario).map((c) => c.id)).toEqual(["word0"]);
    expect(expectedTargets(scenario).map((c) => c.id)).toEqual(["word5"]);
  });
});
