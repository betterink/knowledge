import { createServer } from "node:http";
import type { AddressInfo } from "node:net";

import { afterAll, beforeAll, beforeEach, describe, expect, it, vi } from "vitest";

import {
  approveRequest,
  listDevices,
  listRequests,
  rejectRequest,
  revokeDevice,
} from "@/src/features/devices/lib/admin";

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

  it("lists the tablets waiting for approval", async () => {
    const pending = { request_id: "r1", expires_at: 1, device: { name: "T", info: "P" } };
    answer = { status: 200, body: JSON.stringify([pending]) };
    expect(await listRequests()).toEqual({ kind: "ok", value: [pending] });
    expect(received).toEqual(["GET /admin/pair/requests"]);
  });

  it("approves or rejects exactly the named request", async () => {
    const code = { code: "ABCD-EFGH", fingerprint: "c30112e7ca49095c", expires_at: 1 };
    answer = { status: 200, body: JSON.stringify(code) };
    expect(await approveRequest("a/b?")).toEqual({ kind: "ok", value: code });
    answer = { status: 204, body: "" };
    expect(await rejectRequest("r1")).toMatchObject({ kind: "ok" });
    expect(received).toEqual([
      "POST /admin/pair/requests/a%2Fb%3F/approve",
      "POST /admin/pair/requests/r1/reject",
    ]);
  });

  it("tells an active code from an expired request", async () => {
    answer = { status: 409, body: "" };
    expect(await approveRequest("r1")).toEqual({ kind: "conflict" });
    answer = { status: 404, body: "" };
    expect(await approveRequest("r1")).toEqual({ kind: "missing" });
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
