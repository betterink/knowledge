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

/** "4:05" until the given time, never below "0:00". */
export const timeLeft = (until: number, now = Date.now()): string => {
  const seconds = Math.max(0, Math.ceil((until - now) / 1000));
  return `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}`;
};

/** "c301 12e7 ca49 095c", as the tablet shows it. */
export const grouped = (fingerprint: string): string =>
  fingerprint.match(/.{1,4}/g)?.join(" ") ?? "";
