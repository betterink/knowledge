const UNITS = [
  ["day", 86_400_000],
  ["hour", 3_600_000],
  ["minute", 60_000],
] as const;

const relative = new Intl.RelativeTimeFormat("en");

/** "3 hours ago", or "just now" within the last minute. */
export const ago = (time: number, now = Date.now()): string => {
  const unit = UNITS.find(([, size]) => now - time >= size);
  return unit
    ? relative.format(-Math.floor((now - time) / unit[1]), unit[0])
    : "just now";
};
