import type { Graph } from "@cosmograph/cosmos";
import type { GraphColors } from "../types";
import { COLOR_DEFAULT_LINK, hexToRgba01 } from "../utils/color";
import { clamp01 } from "../../utils/math";

/**
 * Repaints the whole graph: writes point colours, point sizes, edge colours and
 * edge widths straight into Cosmos, then returns the indices that now carry a
 * pinned tooltip (selection plus its direct parents and children).
 *
 * Node colour priority, highest first: hovered result card, selected, parent,
 * child, search hit, default. Focus mode layers on top of that - nodes and
 * edges outside the focus set keep their role colour but have their alpha
 * scaled by the masked-opacity multipliers, so masking never hides a
 * highlight, it only dims it.
 *
 * Cost: one O(E) pass over the edges plus one O(V) pass over the nodes, and it
 * allocates four fresh typed arrays every call. At 10k+ nodes that is a few
 * hundred kB per repaint, and a repaint happens on every result-card hover, so
 * reusing the buffers across calls is the obvious next optimisation.
 *
 * Caller must not pass an empty position buffer; it returns an empty array
 * rather than painting if Cosmos has no positions yet.
 */
export const applyGraphColors = (args: {
  g: Graph;
  links: Float32Array;
  colors: GraphColors;
  size: number;

  selectedIndices: number[];
  parents: number[];
  children: number[];

  searchSet: Set<number>;
  hoveredCardIndex: number | null;
  focusMode?: "off" | "on";
  focusedNodeIndices?: Set<number>;
  maskedPointOpacity?: number;
  maskedLinkOpacity?: number;
  focusPathNodeIndices?: Set<number>;
  focusPathEdgeIndices?: Set<number>;
}): number[] => {
  const {
    g,
    links,
    colors,
    size,
    selectedIndices,
    parents,
    children,
    searchSet,
    hoveredCardIndex,
    focusMode = "off",
    focusedNodeIndices = new Set(),
    maskedPointOpacity = 0.2,
    maskedLinkOpacity = 0.2,
    focusPathNodeIndices = new Set(),
    focusPathEdgeIndices = new Set(),
  } = args;

  const pointMaskMultiplier = focusMode === "on" ? clamp01(maskedPointOpacity) : 1.0;
  const linkMaskMultiplier = focusMode === "on" ? clamp01(maskedLinkOpacity) : 1.0;
  const scaleAlpha = (rgba: [number, number, number, number], factor: number): [number, number, number, number] => [
    rgba[0],
    rgba[1],
    rgba[2],
    rgba[3] * factor,
  ];

  const positions = g.getPointPositions();
  if (!positions || positions.length === 0) return [];

  const pointCount = positions.length / 2;
  const linkCount = links.length / 2;

  const DEFAULT_POINT = hexToRgba01(colors.default, 0.9);
  const SELECTED_POINT = hexToRgba01(colors.selected, 0.9);
  const PARENT_POINT = hexToRgba01(colors.parent, 0.9);
  const CHILD_POINT = hexToRgba01(colors.child, 0.9);
  const HOVER_POINT = hexToRgba01(colors.hover, 0.95);
  const SEARCH_POINT = hexToRgba01(colors.search, 0.9);

  const DEFAULT_POINT_SOLID = hexToRgba01(colors.default, 1.0);
  const SELECTED_POINT_SOLID = hexToRgba01(colors.selected, 1.0);
  const PARENT_POINT_SOLID = hexToRgba01(colors.parent, 1.0);
  const CHILD_POINT_SOLID = hexToRgba01(colors.child, 1.0);
  const HOVER_POINT_SOLID = hexToRgba01(colors.hover, 1.0);
  const SEARCH_POINT_SOLID = hexToRgba01(colors.search, 1.0);

  const pointColors = new Float32Array(pointCount * 4);
  const linkColors = new Float32Array(linkCount * 4);
  const linkWidths = new Float32Array(linkCount);

  const pointSizes = new Float32Array(pointCount);

  const selectedSet = new Set<number>(selectedIndices);
  const parentsSet = new Set<number>(parents);
  const childrenSet = new Set<number>(children);

  const focusVisibleNodes = new Set<number>(focusedNodeIndices);

  if (focusedNodeIndices.size > 0) {
    for (let i = 0; i < links.length; i += 2) {
      const source = links[i];
      const target = links[i + 1];

      if (focusedNodeIndices.has(source) || focusedNodeIndices.has(target)) {
        focusVisibleNodes.add(source);
        focusVisibleNodes.add(target);
      }
    }
  }

  for (const nodeIndex of focusPathNodeIndices) {
    focusVisibleNodes.add(nodeIndex);
  }

  const FOCUSED_LINK = COLOR_DEFAULT_LINK;
  const PARENT_LINK_SOLID = hexToRgba01(colors.parent, 1.0);
  const CHILD_LINK_SOLID = hexToRgba01(colors.child, 1.0);

  // Links
  for (let i = 0; i < links.length; i += 2) {
    const edgeIndex = i / 2;
    const source = links[i];
    const target = links[i + 1];

    const isFocusedLink =
      focusedNodeIndices.has(source) ||
      focusedNodeIndices.has(target) ||
      focusPathEdgeIndices.has(edgeIndex);

    let color = [...COLOR_DEFAULT_LINK.slice(0, 3), 0.6] as [number, number, number, number];
    let width = 2;

    let isRelated = false;
    if (selectedSet.size > 0) {
      if (selectedSet.has(target)) {
        color = PARENT_POINT;
        width = 3;
        isRelated = true;
      } else if (selectedSet.has(source)) {
        color = CHILD_POINT;
        width = 3;
        isRelated = true;
      }
    }

    if (isFocusedLink) {
      if (isRelated) {
        color = selectedSet.has(target) ? PARENT_LINK_SOLID : CHILD_LINK_SOLID;
      } else {
        color = FOCUSED_LINK;
      }
      width = Math.max(width, 3);
    }

    const isMaskedLink =
      focusMode === "on" &&
      !isFocusedLink;

    if (isMaskedLink) {
      color = scaleAlpha(color, linkMaskMultiplier);
    }

    linkColors.set(color, edgeIndex * 4);
    linkWidths[edgeIndex] = width;
  }

  // Points priority: hoveredCard > selected > parent > child > searched > default
  for (let i = 0; i < pointCount; i++) {
    let color = DEFAULT_POINT;
    let pointSize = size;
    const isFocused = focusVisibleNodes.has(i);

    if (hoveredCardIndex != null && hoveredCardIndex === i) {
      color = isFocused ? HOVER_POINT_SOLID : HOVER_POINT;
      pointSize = size * 1.75;
    } else if (selectedSet.has(i)) {
      color = isFocused ? SELECTED_POINT_SOLID : SELECTED_POINT;
    } else if (parentsSet.has(i)) {
      color = isFocused ? PARENT_POINT_SOLID : PARENT_POINT;
    } else if (childrenSet.has(i)) {
      color = isFocused ? CHILD_POINT_SOLID : CHILD_POINT;
    } else if (searchSet.has(i)) {
      color = isFocused ? SEARCH_POINT_SOLID : SEARCH_POINT;
      pointSize = size * 1.5;
    } else if (isFocused) {
      color = DEFAULT_POINT_SOLID;
    }

    if (isFocused) {
      pointSize = Math.max(pointSize, size * 1.5);
    }

    if (focusMode === "on" && !isFocused) {
      color = scaleAlpha(color, pointMaskMultiplier);
    }

    pointColors.set(color, i * 4);
    pointSizes[i] = pointSize;
  }

  g.setPointColors(pointColors);
  g.setPointSizes(pointSizes);
  g.setLinkColors(linkColors);
  g.setLinkWidths(linkWidths);

  return Array.from(new Set<number>([...selectedIndices, ...parents, ...children]));
};
