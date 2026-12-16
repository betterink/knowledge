import type { FC } from "react";

import { diffSegments } from "@/src/features/reading/lib/reading";
import type { Splice } from "@/src/features/runs/types";

interface Props {
  source: string;
  splices: Splice[];
}

const STYLE = {
  same: undefined,
  removed: "text-signal line-through",
  added: "bg-cobalt-tint text-ink",
};

/** The note with a proposal's removals struck and additions tinted. */
export const SpliceDiff: FC<Props> = ({ source, splices }) => (
  <div className="border-l border-border py-0.5 pl-2.5 text-[11px] break-words whitespace-pre-wrap text-ink-2">
    {diffSegments(source.trimEnd(), splices).map((segment, at) => (
      <span key={at} className={STYLE[segment.kind]}>
        {segment.text}
      </span>
    ))}
  </div>
);
