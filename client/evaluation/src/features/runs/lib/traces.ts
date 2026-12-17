import { readdir, readFile } from "node:fs/promises";
import path from "node:path";

import { connection } from "next/server";
import { cache } from "react";

import type { Run, Scenario } from "@/src/features/runs/types";

const EXTENSION = ".jsonl";

const directory = () =>
  process.env.EVALUATION_TRACES ??
  path.resolve(process.cwd(), "../../core/build/recognition");

export const parseTrace = (text: string): Scenario[] =>
  text
    .split("\n")
    .filter(Boolean)
    .map((line) => ({ tags: [], ...JSON.parse(line) }) as Scenario);

/** Names of the trace files, one run each; empty before the first run. */
export const listRuns = cache(async (): Promise<string[]> => {
  await connection();
  const files = await readdir(directory()).catch(() => [] as string[]);
  return files
    .filter((file) => file.endsWith(EXTENSION))
    .map((file) => file.slice(0, -EXTENSION.length))
    .sort();
});

export const readRun = cache(async (name: string): Promise<Run | null> => {
  if (!(await listRuns()).includes(name)) return null;
  const text = await readFile(path.join(directory(), name + EXTENSION), "utf8");
  return { name, scenarios: parseTrace(text) };
});
