import { createServer } from "node:http";
import type { AddressInfo } from "node:net";

import { afterAll, beforeAll, beforeEach, describe, expect, it, vi } from "vitest";

import { listDevices, revokeDevice } from "@/src/features/devices/lib/admin";

const device = { device_id: "d1", name: "Tablet", paired_at: 1, last_seen: 2 };

describe("Core's admin port", () => {
  let answer = { status: 200, body: "" };
  const received: string[] = [];
  const core = createServer((request, response) => {
    received.push(`${request.method} ${request.url}`);
    response.writeHead(answer.status).end(answer.body);
  });

  beforeAll(async () => {
    await new Promise<void>((ready) => core.listen(0, "127.0.0.1", ready));
    const { port } = core.address() as AddressInfo;
    vi.stubEnv("CORE_ADMIN_URL", `http://127.0.0.1:${port}`);
  });
  afterAll(() => {
    core.close();
    vi.unstubAllEnvs();
  });
  beforeEach(() => received.splice(0));

  it("lists the paired devices", async () => {
    answer = { status: 200, body: JSON.stringify([device]) };
    expect(await listDevices()).toEqual({ kind: "ok", value: [device] });
    expect(received).toEqual(["GET /admin/devices"]);
  });

  it("revokes exactly the named device", async () => {
    answer = { status: 204, body: "" };
    expect(await revokeDevice("a&device_id=b")).toMatchObject({ kind: "ok" });
    expect(received).toEqual(["DELETE /admin/devices?device_id=a%26device_id%3Db"]);
  });

  it("reports a device that is already gone", async () => {
    answer = { status: 404, body: "" };
    expect(await revokeDevice("d1")).toEqual({ kind: "missing" });
  });

  it("is unreachable when it fails, answers nonsense or is down", async () => {
    answer = { status: 500, body: "[]" };
    expect(await listDevices()).toEqual({ kind: "unreachable" });
    answer = { status: 200, body: "<html>" };
    expect(await listDevices()).toEqual({ kind: "unreachable" });
    vi.stubEnv("CORE_ADMIN_URL", "http://127.0.0.1:1");
    expect(await listDevices()).toEqual({ kind: "unreachable" });
  });
});
