/** One line of an recognition trace, as core's evaluation runner writes it. */
export interface Scenario {
  requestId: string;
  family: string;
  tags: string[];
  verdict: Verdict;
  wrong: "TARGET" | "TEXT" | "OPERATION" | "EXTRA_EDIT" | null;
  stage: "MODEL" | "VERIFICATION" | "ERROR" | null;
  latencyMs: number;
  source: string;
  request: ConversionRequest;
  measurements: string;
  answer: { acceptable: ExpectedExplanation[]; mayAsk: boolean };
  explanation: Reading[][] | null;
  dropped: Dropped[];
  outcomes: Record<string, GroupOutcome>;
  error: string | null;
}

export interface Run {
  name: string;
  scenarios: Scenario[];
}

export const VERDICTS = [
  "CORRECT",
  "ASKED",
  "NEEDLESS_ASK",
  "WRONG",
  "INCOMPLETE",
  "ERROR",
] as const;
export type Verdict = (typeof VERDICTS)[number];

export type StrokeRole = "CONTENT" | "MARK" | "ANCHOR" | "CONNECTOR";

export interface Rect {
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface Candidate {
  id: string;
  blockId: string;
  kind: string;
  start: number;
  end: number;
  markdown: string;
  bounds: Rect[];
}

export interface Stroke {
  id: string;
  samples: { x: number; y: number; elapsedMs: number; pressure: number }[];
}

export interface InkGroup {
  kind: "ink_group";
  groupId: string;
  revision: number;
  candidates: Candidate[];
  strokes: Stroke[];
  capture: {
    region: Rect;
    pixelsPerUnit: number;
    inkCrop: { pngBase64: string };
    pageCrop: { pngBase64: string };
  };
}

export interface ExplicitCommand {
  kind: "explicit_command";
  groupId: string;
  revision: number;
  candidates: Candidate[];
}

export interface ConversionRequest {
  requestId: string;
  notePath: string;
  baseSourceHash: string;
  actions: (InkGroup | ExplicitCommand)[];
}

export interface Operation {
  kind: string;
  targetId: string;
  text?: string;
}

export interface Reading {
  groupId: string;
  operation: Operation;
  strokes: Record<string, StrokeRole>;
}

export interface Dropped {
  edit: number;
  reading: number | null;
  reason: string;
  rejection: string | null;
}

export interface Splice {
  start: number;
  end: number;
  text: string;
}

export interface Proposal {
  proposalId: string;
  strokeIds: string[];
  splices: Splice[];
}

export type ReviewableEdit =
  | ({ kind: "proposed" } & Proposal)
  | { kind: "ambiguous"; editId: string; choices: { label: string; proposal: Proposal }[] };

export type GroupOutcome =
  | { kind: "recognised"; recognitionId: string; edits: ReviewableEdit[]; unresolvedStrokeIds: string[] }
  | { kind: "merged"; groupId: string }
  | { kind: "unresolved"; strokeIds: string[] }
  | { kind: "rejected"; reason: string };

export interface ExpectedExplanation {
  edits: { groupId: string; operation: Operation; strokeIds: string[] }[];
  unresolvedStrokeIds: string[];
  markdown: string;
}
