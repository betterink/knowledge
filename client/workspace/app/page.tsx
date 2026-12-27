import { redirect } from "next/navigation";

import { listRuns } from "@/src/features/runs";

export default async function HomePage() {
  const [first] = await listRuns();
  redirect(first ? `/${first}` : "/devices");
}
