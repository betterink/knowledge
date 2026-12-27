import type { FC, ReactNode } from "react";

import { listRuns } from "@/src/features/runs/lib/traces";
import { Label, Nav } from "@/src/shared/ui";

interface Props {
  section: "devices" | "evaluation";
  sidebar: ReactNode;
  footer?: string;
  children: ReactNode;
}

/** One bordered sheet: sticky nav, sidebar, main and footer bar. */
export const AppShell: FC<Props> = async ({
  section,
  sidebar,
  footer,
  children,
}) => (
  <div className="sheet mx-auto w-full max-w-[1440px]">
    <Nav
      brand="Knowledge"
      brandHref="/"
      tagline="Workspace"
      items={[
        { index: "01", label: "Devices", href: "/devices", active: section === "devices" },
        ...((await listRuns()).length > 0
          ? [{ index: "02", label: "Evaluation", href: "/", active: section === "evaluation" }]
          : []),
      ]}
      className="site-chrome sticky top-0 z-20 h-auto min-h-(--bar-h) flex-wrap gap-6 px-5 py-2.5"
    />
    <div className="grid grid-cols-1 lg:grid-cols-[288px_minmax(0,1fr)]">
      <aside className="site-chrome order-last border-t border-border lg:order-none lg:border-t-0 lg:border-r">
        <div className="site-chrome flex flex-col lg:sticky lg:top-(--bar-h) lg:max-h-[calc(100vh-var(--bar-h))] lg:overflow-y-auto">
          {sidebar}
        </div>
      </aside>
      <main className="flex min-w-0 flex-col">{children}</main>
    </div>
    <footer className="site-chrome flex min-h-(--bar-h) flex-wrap items-center justify-between gap-x-6 gap-y-2 border-t border-border px-5 py-2.5">
      {section === "evaluation" && <Label>Synthetic handwriting</Label>}
      {footer && <Label>{footer}</Label>}
    </footer>
  </div>
);
