import Link from "next/link";
import type { FC } from "react";

import { facets, runHref, type Filter } from "@/src/features/runs/lib/tags";
import type { Run } from "@/src/features/runs/types";
import { SidebarPanel } from "@/src/features/shell";
import { Label } from "@/src/shared/ui";

interface Props {
  run: Run;
  filter: Filter;
}

/** Each facet's tags with correct of total; picks a tag or a grouping. */
export const TagFilters: FC<Props> = ({ run, filter }) => {
  const toggled = (key: "tag" | "group", value: string) =>
    runHref(run.name, {
      ...filter,
      [key]: filter[key] === value ? undefined : value,
    });
  return facets(run.scenarios).map(([facet, counts]) => (
    <SidebarPanel key={facet} title={facet}>
      <div className="flex flex-col gap-2">
        <Link href={toggled("group", facet)} aria-current={filter.group === facet}>
          <Label tone={filter.group === facet ? "accent" : "muted"}>
            Group by {facet}
          </Label>
        </Link>
        {counts.map(({ tag, value, total, correct }) => (
          <Link
            key={tag}
            href={toggled("tag", tag)}
            aria-current={filter.tag === tag}
            className="flex justify-between"
          >
            <Label tone={filter.tag === tag ? "accent" : "ink"}>
              {value.replaceAll("_", " ")}
            </Label>
            <Label>
              {correct}/{total}
            </Label>
          </Link>
        ))}
      </div>
    </SidebarPanel>
  ));
};
