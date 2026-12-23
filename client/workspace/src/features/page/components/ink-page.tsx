import type { FC } from "react";

import {
  pageCandidates,
  pageExtent,
  printedRuns,
} from "@/src/features/page/lib/layout";
import {
  expectedTargets,
  inkGroups,
  modelTargets,
  strokeRoles,
} from "@/src/features/runs/lib/scenario";
import type { Rect, Scenario, StrokeRole } from "@/src/features/runs/types";

export const ROLE_COLOR: Record<StrokeRole | "NONE", string> = {
  CONTENT: "var(--color-cobalt)",
  MARK: "var(--color-signal)",
  ANCHOR: "var(--color-ink)",
  CONNECTOR: "var(--color-live)",
  NONE: "var(--color-ink-3)",
};
export const GROUP_COLORS = [
  "var(--color-cobalt)",
  "var(--color-signal)",
  "var(--color-live)",
  "var(--color-ink)",
];

interface Props {
  scenario: Scenario;
  colorBy?: "role" | "group";
  boxes?: boolean;
  ids?: boolean;
  crops?: boolean;
  /** Stroke IDs to emphasise; every other stroke dims. */
  hot?: string[];
}

const grown = (rect: Rect, by: number): Rect => ({
  x: rect.x - by,
  y: rect.y - by,
  width: Math.max(rect.width, 3) + 2 * by,
  height: rect.height + 2 * by,
});

/** The note with the request's pen strokes, targets and crop regions. */
export const InkPage: FC<Props> = ({
  scenario,
  colorBy = "role",
  boxes,
  ids,
  crops,
  hot,
}) => {
  const groups = inkGroups(scenario);
  const candidates = pageCandidates(scenario);
  const roles = strokeRoles(scenario);
  const { width, height } = pageExtent(scenario);
  return (
    <svg
      viewBox={`0 0 ${width} ${height}`}
      role="img"
      aria-label={`${scenario.family}: the note with its pen strokes`}
      className="block h-auto w-full"
    >
      {printedRuns(scenario).map((run, index) => (
        <text
          key={index}
          x={run.x}
          y={run.baseline}
          textLength={run.width}
          lengthAdjust="spacingAndGlyphs"
          className="ink-page__print"
        >
          {run.text}
        </text>
      ))}
      {candidates
        .filter((c) => c.kind === "TASK_BOX")
        .flatMap((c) => c.bounds)
        .map((rect, index) => (
          <rect key={index} {...rect} className="ink-page__task" />
        ))}
      {boxes &&
        candidates
          .filter((candidate) => candidate.kind !== "BLOCK")
          .map((candidate) => (
            <rect
              key={candidate.id}
              {...candidate.bounds[0]}
              className="ink-page__candidate"
            >
              <title>{`${candidate.id} ${candidate.kind} ${candidate.start}..${candidate.end}`}</title>
            </rect>
          ))}
      {crops &&
        groups.map((group) => (
          <rect
            key={group.groupId}
            {...group.capture.region}
            className="ink-page__crop"
          />
        ))}
      {modelTargets(scenario).map((target) => (
        <rect
          key={target.id}
          {...grown(target.bounds[0], 1.5)}
          className="ink-page__target"
        />
      ))}
      {expectedTargets(scenario).map((target) => (
        <rect
          key={target.id}
          {...grown(target.bounds[0], 3.5)}
          className="ink-page__expected"
        />
      ))}
      {groups.flatMap((group, groupIndex) =>
        group.strokes
          .filter((stroke) => stroke.samples.length > 0)
          .map((stroke) => {
            const points = stroke.samples
              .map((s) => `${s.x.toFixed(1)},${s.y.toFixed(1)}`)
              .join(" ");
            const first = stroke.samples[0];
            const last = stroke.samples[stroke.samples.length - 1];
            const role = roles[stroke.id];
            const emphasised = hot?.includes(stroke.id);
            return (
              <g key={stroke.id} opacity={hot && !emphasised ? 0.15 : 1}>
                <polyline
                  points={points}
                  className="ink-page__stroke"
                  strokeWidth={emphasised ? 2.6 : 1.5}
                  stroke={
                    colorBy === "group"
                      ? GROUP_COLORS[groupIndex % GROUP_COLORS.length]
                      : ROLE_COLOR[role ?? "NONE"]
                  }
                />
                <polyline points={points} className="ink-page__hit">
                  <title>
                    {`${stroke.id} in ${group.groupId}\nrole: ${role ?? "none, left as ink"}\ntime: ${first.elapsedMs}..${last.elapsedMs} ms\nsamples: ${stroke.samples.length}`}
                  </title>
                </polyline>
                {ids && (
                  <text x={first.x + 2} y={first.y - 3} className="ink-page__id">
                    {stroke.id}
                  </text>
                )}
              </g>
            );
          }),
      )}
    </svg>
  );
};
