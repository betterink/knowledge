const rect = (x: number, width: number) => ({ x, y: 10, width, height: 20 });
const candidate = (
  id: string,
  kind: string,
  start: number,
  end: number,
  x: number,
  width: number,
) => ({ id, blockId: "block0", kind, start, end, markdown: "", bounds: [rect(x, width)] });

/** One trace line: two words, one stroke off the column. */
export const line = JSON.stringify({
  requestId: "case-0",
  family: "case",
  source: "Ship Friday.\n",
  request: {
    actions: [
      {
        kind: "ink_group",
        groupId: "group0",
        candidates: [
          candidate("word0", "WORD", 0, 4, 60, 40),
          candidate("word5", "WORD", 5, 11, 110, 60),
          candidate("block0", "BLOCK", 0, 12, 60, 440),
        ],
        strokes: [
          { id: "s0", samples: [{ x: 700, y: 90, elapsedMs: 0, pressure: 0.5 }] },
          { id: "s1", samples: [] },
        ],
        capture: { region: rect(0, 300) },
      },
    ],
  },
  answer: {
    acceptable: [
      {
        edits: [
          { groupId: "group0", operation: { kind: "delete_range", targetId: "word5" }, strokeIds: ["s0"] },
        ],
      },
    ],
  },
  explanation: [
    [
      { groupId: "group0", operation: { kind: "wrap_range", targetId: "word0" }, strokes: { s0: "MARK" } },
      { groupId: "group0", operation: { kind: "delete_range", targetId: "word0" }, strokes: { s0: "CONTENT" } },
    ],
  ],
});
