import React from "react";
import { initialPointPositions, initialLinks } from "../demo-graph";
import {
  DEFAULT_GRAPH_COLORS,
  DEFAULT_MASKED_LINK_OPACITY,
  DEFAULT_MASKED_POINT_OPACITY,
  DEFAULT_POINT_SIZE,
} from "../graph/config";
import type { GraphConfig } from "../graph/types";
import type { LoadedGraph } from "../graph/api/graphs";

/**
 * Owns what the currently loaded graph *is*: its geometry, its labels, its
 * hash and how it is drawn. Starts on the bundled demo graph.
 *
 * This exists to fix an inversion. MainApp held all of it and handed seven
 * setters to useGraphLoader, which was the only thing that wrote them
 * together. That made the loader's applyLoadedGraph depend on seventeen
 * values and left no single place that defined a loaded graph. Ownership now
 * sits with the state: useGraphData says what a graph is, useGraphLoader says
 * how one arrives.
 *
 * `initialLayout` is kept apart from `pointPositions` so the original layout
 * survives dragging and can be restored.
 */
export function useGraphData() {
  const [pointPositions, setPointPositions] = React.useState<Float32Array>(
    new Float32Array(initialPointPositions)
  );
  const [initialLayout, setInitialLayout] = React.useState<Float32Array>(
    new Float32Array(initialPointPositions)
  );
  const [links, setLinks] = React.useState<Float32Array>(new Float32Array(initialLinks));
  const [nodeNames, setNodeNames] = React.useState<string[] | null>(null);
  const [currentGraphHash, setCurrentGraphHash] = React.useState<string | null>(null);
  const [graphConfig, setGraphConfig] = React.useState<GraphConfig>({
    pointSize: DEFAULT_POINT_SIZE,
    colors: DEFAULT_GRAPH_COLORS,
    maskedPointOpacity: DEFAULT_MASKED_POINT_OPACITY,
    maskedLinkOpacity: DEFAULT_MASKED_LINK_OPACITY,
  });

  /**
   * Replaces the whole graph from a backend payload, in one place.
   *
   * Only the point size comes from the payload's config; the palette and the
   * mask opacities are user settings and are deliberately preserved, which is
   * why this is a functional update rather than a replacement.
   *
   * Stable: every dependency is a `useState` setter, so callers can list it in
   * a dependency array without re-creating themselves on each render.
   */
  const applyGraphData = React.useCallback(
    (data: LoadedGraph) => {
      setCurrentGraphHash(data.graph_hash ?? null);

      setPointPositions(new Float32Array(data.canvas_positions));
      setInitialLayout(new Float32Array(data.canvas_positions));
      setLinks(new Float32Array(data.links));

      setNodeNames(data.names ? data.names : null);

      setGraphConfig((prev) => ({
        ...prev,
        pointSize: data.config?.point_size ?? prev.pointSize,
      }));
    },
    []
  );

  return {
    pointPositions,
    initialLayout,
    links,
    nodeNames,
    currentGraphHash,
    graphConfig,

    setPointPositions,
    setInitialLayout,
    setLinks,
    setNodeNames,
    setCurrentGraphHash,
    setGraphConfig,

    applyGraphData,
  };
}

/** What `useGraphData` returns, for hooks and components that receive it whole. */
export type GraphDataApi = ReturnType<typeof useGraphData>;
