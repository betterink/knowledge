import type { FC, ReactNode } from "react";

import { Label } from "@/src/shared/ui";

interface Props {
  title: string;
  index?: string;
  children: ReactNode;
}

/** One titled block of the sidebar. */
export const SidebarPanel: FC<Props> = ({ title, index, children }) => (
  <div className="side-panel relative flex flex-col gap-3 border-b border-border p-5 last:border-b-0">
    <div className="flex items-center justify-between">
      <Label tone="ink">{title}</Label>
      {index && <Label tone="accent">{index}</Label>}
    </div>
    {children}
  </div>
);
