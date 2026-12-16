import type { FC } from "react";

import type { Verdict } from "@/src/features/runs/types";
import { Label, Marker } from "@/src/shared/ui";

const MARK: Record<Verdict, string> = {
  CORRECT: "bg-live",
  ASKED: "bg-cobalt",
  NEEDLESS_ASK: "border-2 border-signal bg-transparent",
  INCOMPLETE: "border-2 border-signal bg-transparent",
  WRONG: "bg-signal",
  ERROR: "bg-signal",
};

interface Props {
  verdict: Verdict;
  /** Only the square, with the name as its tooltip. */
  bare?: boolean;
}

/** A verdict as a status square and its name. */
export const VerdictTag: FC<Props> = ({ verdict, bare }) => (
  <span
    title={verdict.replace("_", " ").toLowerCase()}
    className="inline-flex items-center gap-2 whitespace-nowrap"
  >
    <Marker className={MARK[verdict]} />
    {!bare && <Label tone="ink">{verdict.replace("_", " ")}</Label>}
  </span>
);
