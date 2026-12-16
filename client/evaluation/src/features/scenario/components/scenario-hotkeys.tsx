"use client";

import { useRouter } from "next/navigation";
import { useEffect, type FC } from "react";

interface Props {
  previous?: string;
  next?: string;
}

/** J opens the next scenario and K the previous one. */
export const ScenarioHotkeys: FC<Props> = ({ previous, next }) => {
  const router = useRouter();
  useEffect(() => {
    const onKey = (event: KeyboardEvent) => {
      const href = { j: next, k: previous }[event.key];
      if (!href || event.target instanceof HTMLSelectElement) return;
      router.push(href);
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [router, previous, next]);
  return null;
};
