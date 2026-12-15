"use client";

import Image from "next/image";
import { useState, type FC } from "react";

import { InkPage } from "@/src/features/page";
import { useHotStrokes } from "@/src/features/reading/components/hot-strokes";
import { inkGroups } from "@/src/features/runs/lib/scenario";
import type { Scenario } from "@/src/features/runs/types";
import { PageLegend } from "@/src/features/scenario/components/page-legend";
import { Corners, Label, Panel } from "@/src/shared/ui";

interface Props {
  scenario: Scenario;
}

const LAYERS = [
  ["boxes", "Candidate boxes"],
  ["ids", "Stroke IDs"],
  ["crops", "Crop regions"],
] as const;

/** The drawn page with its layer controls and the crops the model saw. */
export const PagePanel: FC<Props> = ({ scenario }) => {
  const hot = useHotStrokes();
  const [colorBy, setColorBy] = useState<"role" | "group">("role");
  const [layers, setLayers] = useState({ boxes: false, ids: false, crops: true });
  return (
    <Panel title="Payload drawn as a page" index="02" className="min-w-0">
      <div className="flex flex-wrap items-center gap-x-4 gap-y-2">
        <Label as="div" className="flex items-center gap-2">
          <label htmlFor="page-color">Colour by</label>
          <select
            id="page-color"
            value={colorBy}
            onChange={(event) =>
              setColorBy(event.target.value === "group" ? "group" : "role")
            }
            className="h-6 border border-border bg-panel"
          >
            <option value="role">model role</option>
            <option value="group">ink group</option>
          </select>
        </Label>
        {LAYERS.map(([key, label]) => (
          <label key={key} className="label flex cursor-pointer items-center gap-1.5">
            <input
              type="checkbox"
              checked={layers[key]}
              onChange={(event) =>
                setLayers({ ...layers, [key]: event.target.checked })
              }
              className="accent-cobalt"
            />
            {label}
          </label>
        ))}
      </div>
      <Corners className="graph">
        <InkPage scenario={scenario} colorBy={colorBy} hot={hot} {...layers} />
      </Corners>
      <PageLegend scenario={scenario} colorBy={colorBy} crops={layers.crops} />
      <div className="section-header pt-2">
        <Label tone="ink">Images sent to the model</Label>
        <span className="rule" />
      </div>
      <div className="grid grid-cols-[repeat(auto-fill,minmax(180px,1fr))] gap-3.5">
        {inkGroups(scenario).flatMap(({ groupId, capture }) =>
          (["pageCrop", "inkCrop"] as const).map((crop) => (
            <figure key={groupId + crop} className="m-0 flex flex-col gap-1.5">
              <Image
                unoptimized
                src={`data:image/png;base64,${capture[crop].pngBase64}`}
                width={Math.round(capture.region.width * capture.pixelsPerUnit)}
                height={Math.round(capture.region.height * capture.pixelsPerUnit)}
                alt={`${groupId} ${crop === "pageCrop" ? "page crop" : "ink crop"}`}
                className="h-auto w-full mix-blend-multiply"
              />
              <Label as="div">
                {groupId} / {crop === "pageCrop" ? "page crop" : "ink crop"}
              </Label>
            </figure>
          )),
        )}
      </div>
    </Panel>
  );
};
