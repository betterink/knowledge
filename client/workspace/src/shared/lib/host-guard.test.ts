import { describe, expect, it } from "vitest";

import { isHostRequest } from "@/src/shared/lib/host-guard";

const request = (method: string, host: string | null, origin: string | null) =>
  isHostRequest({ method, host, origin });

describe("a request to the host-local workspace", () => {
  it("is accepted from loopback names on any port", () => {
    ["127.0.0.1:3000", "localhost:18530", "[::1]:3000", "localhost"].forEach(
      (host) => expect(request("GET", host, null)).toBe(true),
    );
  });

  it("is rejected for any other or missing Host", () => {
    [null, "", "192.168.0.10:3000", "attacker.example", "localhost.attacker.example:3000"].forEach(
      (host) => expect(request("GET", host, null)).toBe(false),
    );
  });

  it("is rejected when Origin is a different site", () => {
    expect(request("GET", "127.0.0.1:3000", "http://attacker.example")).toBe(false);
    expect(request("POST", "127.0.0.1:3000", "http://localhost:3000")).toBe(false);
  });

  it("changes state only with its own Origin", () => {
    expect(request("POST", "127.0.0.1:3000", "http://127.0.0.1:3000")).toBe(true);
    expect(request("DELETE", "localhost:3000", null)).toBe(false);
  });
});
