import type { Candidate, Rect, Scenario } from "@/src/features/runs/types";
import { inkGroups } from "@/src/features/runs/lib/scenario";

/** Printed text placed by the bounds of its first and last word. */
export interface PrintedRun {
  text: string;
  x: number;
  baseline: number;
  width?: number;
}

const BASELINE = 0.79;
const MIN_WIDTH = 640;
const MARGIN = 16;

export const pageCandidates = (scenario: Scenario): Candidate[] =>
  inkGroups(scenario)[0]?.candidates ?? [];

/** Each block's words stretched over their bounds, then its trailing text. */
export const printedRuns = (scenario: Scenario): PrintedRun[] => {
  const candidates = pageCandidates(scenario);
  return candidates
    .filter((block) => block.kind === "BLOCK")
    .flatMap((block) => {
      const words = candidates
        .filter((c) => c.kind === "WORD" && c.blockId === block.blockId)
        .sort((a, b) => a.start - b.start);
      const first = words[0];
      const last = words[words.length - 1];
      if (!first || !last) return [];
      const from = first.bounds[0];
      const to = last.bounds[0];
      const baseline = from.y + from.height * BASELINE;
      return [
        {
          text: scenario.source.slice(first.start, last.end),
          x: from.x,
          baseline,
          width: to.x + to.width - from.x,
        },
        {
          text: scenario.source.slice(last.end, block.end),
          x: to.x + to.width,
          baseline,
        },
      ];
    });
};

/** A box that holds every candidate, stroke and crop region. */
export const pageExtent = (
  scenario: Scenario,
): { width: number; height: number } => {
  const groups = inkGroups(scenario);
  const rects: Rect[] = [
    ...pageCandidates(scenario).flatMap((candidate) => candidate.bounds),
    ...groups.map((group) => group.capture.region),
  ];
  const samples = groups.flatMap((g) => g.strokes.flatMap((s) => s.samples));
  return {
    width: Math.ceil(
      Math.max(
        MIN_WIDTH,
        ...rects.map((r) => r.x + r.width + MARGIN),
        ...samples.map((sample) => sample.x + MARGIN),
      ),
    ),
    height: Math.ceil(
      Math.max(
        ...rects.map((r) => r.y + r.height + MARGIN),
        ...samples.map((sample) => sample.y + MARGIN),
      ),
    ),
  };
};
