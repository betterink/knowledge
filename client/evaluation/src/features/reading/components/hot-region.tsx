"use client";

import type { FC, ReactNode } from "react";

import { useSetHotStrokes } from "@/src/features/reading/components/hot-strokes";

interface Props {
  strokes: string[];
  children: ReactNode;
}

/** Lights its strokes on the drawn page while hovered. */
export const HotRegion: FC<Props> = ({ strokes, children }) => {
  const setHot = useSetHotStrokes();
  return (
    <div
      onMouseEnter={() => setHot(strokes)}
      onMouseLeave={() => setHot(undefined)}
      className="flex flex-col gap-1.5 border-t border-rule p-2.5 first:border-t-0 hover:bg-canvas"
    >
      {children}
    </div>
  );
};
