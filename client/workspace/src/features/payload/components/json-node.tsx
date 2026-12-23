"use client";

import { useState, type FC } from "react";

interface Props {
  name?: string | number;
  value: unknown;
  depth?: number;
}

const LONG = 160;
const OPEN_DEPTH = 2;
const OPEN_SIZE = 12;

const isLeaf = (value: unknown) => value === null || typeof value !== "object";

/** A JSON value as a collapsible tree; children mount when opened. */
export const JsonNode: FC<Props> = ({ name, value, depth = 0 }) => {
  const entries = isLeaf(value) ? [] : Object.entries(value as object);
  const small = entries.length <= 4 && entries.every(([, each]) => isLeaf(each));
  const [open, setOpen] = useState(
    depth < OPEN_DEPTH && !small && entries.length <= OPEN_SIZE,
  );
  const key = name !== undefined && (
    <span className="text-cobalt">{name}: </span>
  );
  if (isLeaf(value)) {
    const long = typeof value === "string" && value.length > LONG;
    return (
      <div className="ml-7 break-all whitespace-pre-wrap">
        {key}
        {JSON.stringify(long ? value.slice(0, 48) : value)}
        {long && (
          <span className="text-ink-3">
            {" "}
            … {value.length.toLocaleString("en")} characters
          </span>
        )}
      </div>
    );
  }
  return (
    <details
      open={open}
      onToggle={(event) => setOpen(event.currentTarget.open)}
      className="ml-3.5"
    >
      <summary className="cursor-pointer">
        {key}
        <span className="text-ink-3">
          {Array.isArray(value) ? `[${entries.length}]` : `{${entries.length}}`}
          {small && ` ${JSON.stringify(value).slice(0, 110)}`}
        </span>
      </summary>
      {open &&
        entries.map(([child, each]) => (
          <JsonNode
            key={child}
            name={Array.isArray(value) ? Number(child) : child}
            value={each}
            depth={depth + 1}
          />
        ))}
    </details>
  );
};
