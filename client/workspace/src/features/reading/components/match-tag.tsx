import type { FC } from "react";

import { Label, Marker } from "@/src/shared/ui";

interface Props {
  good: boolean;
  children: string;
}

/** A green or red square with a short statement. */
export const MatchTag: FC<Props> = ({ good, children }) => (
  <span className="inline-flex items-center gap-2">
    <Marker className={good ? "bg-live" : "bg-signal"} />
    <Label>{children}</Label>
  </span>
);
