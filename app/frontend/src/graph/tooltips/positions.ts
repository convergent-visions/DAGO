import type { Graph } from "@cosmograph/cosmos";

/** A tooltip placed in viewport coordinates, ready for a fixed-position div. */
export type NodeTooltip = {
  index: number;
  x: number;
  y: number;
  content: string;
};

/**
 * Projects each pinned node to viewport coordinates for its tooltip.
 *
 * Offsets by -30px on both axes so the tooltip sits above and left of the node
 * rather than under the cursor. Indices outside the current position buffer are
 * skipped, which matters because a tooltip can outlive the graph it belongs to
 * by one render after a reload.
 */
export const computePinnedTooltips = (
  g: Graph,
  el: HTMLDivElement,
  indices: number[],
  getName: (idx: number) => string
): NodeTooltip[] => {
  if (!indices.length) return [];

  const positions = g.getPointPositions();
  if (!positions || positions.length === 0) return [];

  const rect = el.getBoundingClientRect();
  const next: NodeTooltip[] = [];

  for (const idx of indices) {
    if (idx < 0 || idx * 2 + 1 >= positions.length) continue;

    const xSpace = positions[2 * idx];
    const ySpace = positions[2 * idx + 1];

    const [sx, sy] = g.spaceToScreenPosition([xSpace, ySpace]);

    next.push({
      index: idx,
      x: rect.left + sx - 30,
      y: rect.top + sy - 30,
      content: getName(idx),
    });
  }

  return next;
};

/**
 * Places the hover tooltip, offset +8px so it trails the cursor.
 *
 * Pass `pointPos` when Cosmos already handed over the node's space position in
 * a hover callback; without it this reads the position buffer instead, which is
 * what the drag handlers do. Returns null if the index is out of range.
 */
export const computeHoverTooltip = (
  g: Graph,
  el: HTMLDivElement,
  index: number,
  getName: (idx: number) => string,
  pointPos?: [number, number]
): NodeTooltip | null => {
  let spacePos: [number, number];

  if (pointPos) {
    spacePos = pointPos;
  } else {
    const positions = g.getPointPositions();
    if (!positions || index * 2 + 1 >= positions.length) return null;
    spacePos = [positions[2 * index], positions[2 * index + 1]];
  }

  const [sx, sy] = g.spaceToScreenPosition(spacePos);
  const rect = el.getBoundingClientRect();

  return {
    index,
    content: getName(index),
    x: rect.left + sx + 8,
    y: rect.top + sy + 8,
  };
};
