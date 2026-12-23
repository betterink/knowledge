import type { FC, ReactNode } from "react";

import { Label } from "@/src/shared/ui";

interface Props {
  title: string;
  note: string;
  children: ReactNode;
}

/** A captioned box holding the readings of one edit. */
export const EditBox: FC<Props> = ({ title, note, children }) => (
  <div className="border border-rule">
    <div className="flex justify-between gap-2 border-b border-rule bg-canvas px-2.5 py-1.5">
      <Label tone="ink">{title}</Label>
      <Label>{note}</Label>
    </div>
    {children}
  </div>
);
