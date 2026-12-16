import type { Scenario, Verdict } from "@/src/features/runs/types";

/** What the gallery shows: one verdict, one tag, grouped by one facet. */
export interface Filter {
  verdict?: Verdict;
  tag?: string;
  group?: string;
}

export interface TagCount {
  tag: string;
  value: string;
  total: number;
  correct: number;
}

export const facetOf = (tag: string) => tag.slice(0, tag.indexOf(":"));

export const valueOf = (tag: string) => tag.slice(tag.indexOf(":") + 1);

export const matches = (scenario: Scenario, { verdict, tag }: Filter) =>
  (!verdict || scenario.verdict === verdict) &&
  (!tag || scenario.tags.includes(tag));

/** Every tag's count by facet, facets and tags in name order. */
export const facets = (scenarios: Scenario[]): [string, TagCount[]][] => {
  const tags = [...new Set(scenarios.flatMap((each) => each.tags))].sort();
  const counts = tags.map((tag) => {
    const tagged = scenarios.filter((each) => each.tags.includes(tag));
    const correct = tagged.filter((each) => each.verdict === "CORRECT").length;
    return { tag, value: valueOf(tag), total: tagged.length, correct };
  });
  return [...new Set(tags.map(facetOf))].map((facet) => [
    facet,
    counts.filter((count) => facetOf(count.tag) === facet),
  ]);
};

/** Items under each value of a facet; one unnamed section without it. */
export const sections = <T extends { scenario: Scenario }>(
  items: T[],
  facet?: string,
): [string | null, T[]][] => {
  if (!facet) return [[null, items]];
  const has = (item: T, tag: string) => item.scenario.tags.includes(tag);
  const named = facets(items.map((item) => item.scenario))
    .filter(([name]) => name === facet)
    .flatMap(([, counts]) => counts)
    .map(({ tag, value }): [string, T[]] => [
      value,
      items.filter((item) => has(item, tag)),
    ]);
  const rest = items.filter(
    (item) => !item.scenario.tags.some((tag) => facetOf(tag) === facet),
  );
  return rest.length ? [...named, ["none", rest]] : named;
};

/** The gallery of a run under a filter. */
export const runHref = (run: string, filter: Filter = {}) => {
  const query = new URLSearchParams(
    Object.entries(filter).filter(([, value]) => value),
  ).toString();
  return query ? `/${run}?${query}` : `/${run}`;
};
