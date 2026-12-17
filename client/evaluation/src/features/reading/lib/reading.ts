import type { Operation, Splice } from "@/src/features/runs/types";

/** Stroke IDs with consecutive numbers joined: "s0, s2–s4". */
export const strokeRuns = (ids: string[]): string =>
  ids
    .map((id) => Number(id.slice(1)))
    .reduce<[number, number][]>((runs, n) => {
      const last = runs[runs.length - 1];
      return last && n === last[1] + 1
        ? [...runs.slice(0, -1), [last[0], n]]
        : [...runs, [n, n]];
    }, [])
    .map(([from, to]) => (from === to ? `s${from}` : `s${from}–s${to}`))
    .join(", ");

export interface Segment {
  text: string;
  kind: "same" | "removed" | "added";
}

/** The source cut at each splice into kept, removed and added text. */
export const diffSegments = (source: string, splices: Splice[]): Segment[] => {
  const sorted = [...splices].sort((a, b) => a.start - b.start || a.end - b.end);
  const ends = [0, ...sorted.map((splice) => splice.end)];
  return [
    ...sorted.flatMap((splice, at): Segment[] => [
      { text: source.slice(ends[at], splice.start), kind: "same" },
      { text: source.slice(splice.start, splice.end), kind: "removed" },
      { text: splice.text, kind: "added" },
    ]),
    { text: source.slice(ends[ends.length - 1]), kind: "same" } as Segment,
  ].filter((segment) => segment.text);
};

/** Each line of the result, marked when the source does not hold it. */
export const changedLines = (
  source: string,
  result: string,
): { text: string; changed: boolean }[] => {
  const before = new Set(source.split("\n"));
  return result
    .trimEnd()
    .split("\n")
    .map((text) => ({ text, changed: !before.has(text) }));
};

export const sameOperation = (a: Operation, b: Operation): boolean =>
  a.kind === b.kind && a.targetId === b.targetId && (a.text ?? "") === (b.text ?? "");
