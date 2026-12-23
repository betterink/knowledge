const LOOPBACK = new Set(["127.0.0.1", "localhost", "[::1]"]);
const SAFE_METHODS = new Set(["GET", "HEAD", "OPTIONS"]);

const hostname = (host: string): string | undefined =>
  URL.canParse(`http://${host}`) ? new URL(`http://${host}`).hostname : undefined;

/** Accepts only loopback, same-origin requests. */
export const isHostRequest = ({
  method,
  host,
  origin,
}: {
  method: string;
  host: string | null;
  origin: string | null;
}): boolean =>
  !!host &&
  LOOPBACK.has(hostname(host) ?? "") &&
  (origin === `http://${host}` || (origin === null && SAFE_METHODS.has(method)));
