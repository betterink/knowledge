import type { FC } from "react";

import { GROUP_COLORS, ROLE_COLOR } from "@/src/features/page";
import {
  expectedTargets,
  inkGroups,
  modelTargets,
  strokeRoles,
} from "@/src/features/runs/lib/scenario";
import type { Scenario } from "@/src/features/runs/types";
import { Label } from "@/src/shared/ui";

interface Props {
  scenario: Scenario;
  colorBy: "role" | "group";
  crops: boolean;
}

interface Entry {
  label: string;
  color: string;
  box?: "solid" | "dashed";
}

/** Names every colour and outline the page drawing uses. */
export const PageLegend: FC<Props> = ({ scenario, colorBy, crops }) => {
  const groups = inkGroups(scenario);
  const roles = strokeRoles(scenario);
  const strokes = groups.flatMap((group) => group.strokes);
  const entries: Entry[] = [
    ...(colorBy === "group"
      ? groups.map((group, at) => ({
          label: group.groupId,
          color: GROUP_COLORS[at % GROUP_COLORS.length],
        }))
      : [
          ...[...new Set(Object.values(roles))].map((role) => ({
            label: role.toLowerCase(),
            color: ROLE_COLOR[role],
          })),
          ...(strokes.some((stroke) => !roles[stroke.id])
            ? [{ label: "no role, left as ink", color: ROLE_COLOR.NONE }]
            : []),
        ]),
    ...(modelTargets(scenario).length
      ? [{ label: "model target", color: "var(--color-cobalt)", box: "solid" as const }]
      : []),
    ...(expectedTargets(scenario).length
      ? [{ label: "acceptable target", color: "var(--color-live)", box: "dashed" as const }]
      : []),
    ...(crops
      ? [{ label: "crop region", color: "var(--color-border)", box: "dashed" as const }]
      : []),
  ];
  return (
    <div className="flex flex-wrap gap-x-5 gap-y-1.5">
      {entries.map((entry) => (
        <Label key={entry.label} className="inline-flex items-center gap-2">
          <svg width="14" height="10" aria-hidden>
            {entry.box ? (
              <rect
                x="0.5"
                y="0.5"
                width="13"
                height="9"
                fill="none"
                stroke={entry.color}
                strokeDasharray={entry.box === "dashed" ? "3 2" : undefined}
              />
            ) : (
              <rect y="4" width="14" height="2" fill={entry.color} />
            )}
          </svg>
          {entry.label}
        </Label>
      ))}
    </div>
  );
};
