"use client";

import { useRouter } from "next/navigation";
import { useEffect, type FC } from "react";

/** Reloads the page's data every few seconds while it is visible. */
export const AutoRefresh: FC = () => {
  const router = useRouter();
  useEffect(() => {
    const timer = setInterval(() => {
      if (document.visibilityState === "visible") router.refresh();
    }, 3_000);
    return () => clearInterval(timer);
  }, [router]);
  return null;
};
