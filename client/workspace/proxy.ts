import { type NextRequest, NextResponse } from "next/server";

import { isHostRequest } from "@/src/shared/lib/host-guard";

export function proxy(request: NextRequest) {
  const allowed = isHostRequest({
    method: request.method,
    host: request.headers.get("host"),
    origin: request.headers.get("origin"),
  });
  return allowed ? NextResponse.next() : new NextResponse(null, { status: 403 });
}
