import {
  Dispatch,
  SetStateAction,
  useCallback,
  useContext,
  useEffect,
  useRef,
  useMemo,
} from "react";
import { Graph, type GraphConfig } from "@cosmograph/cosmos";
import type { GraphNode } from "../graph/types";
import { AppContext } from "../context/AppContext";
import { useRenderConfig, type RenderConfigInput } from "./useRenderConfig";

import { fetchNodeData } from "../graph/api/node";
import { sleep } from "../graph/utils/time";
import { buildParentsByNode, computeParentsChildren } from "../graph/utils/relationships";
import { useFocusMode } from "./useFocusMode";
import {
  computePinnedTooltips,
  computeHoverTooltip,
} from "../graph/tooltips/positions";
import { createTooltipStore, type TooltipStore } from "../graph/tooltips/store";
import { useTooltipDragBridge } from "./useTooltipDragBridge";
import { applyGraphColors } from "../graph/render/applyColors";

/** Re-exported shape of the render config, owned by useRenderConfig. */
type UseGraphInitialConfig = RenderConfigInput;

export type UseGraphOptions = {
  /** The element Cosmos mounts its canvas into. */
  graphRef: React.RefObject<HTMLDivElement | null>;
  pointPositions: Float32Array;
  links: Float32Array;
  setSelectedNode: Dispatch<SetStateAction<GraphNode | null>>;

  /** Point size, colours and masked opacities; the renderer follows changes. */
  initialConfig?: UseGraphInitialConfig;
  /** Node labels by index, for tooltips and search. */
  names?: string[];

  focusMode?: "off" | "on";
  focusedNodeIndices?: Set<number>;
  setFocusedNodeIndices?: Dispatch<SetStateAction<Set<number>>>;
  /** Shared cache of each node's parents and children, owned by the caller. */
  parentChildrenCacheRef?: React.MutableRefObject<
    Map<number, { parents: number[]; children: number[] }>
  >;
  highlightPathToRoot?: boolean;
};

/**
 * Drives the Cosmos renderer: selection, hover, search highlighting, focus mode
 * and the tooltip-to-canvas drag hand-off.
 *
 * Holds no React state of its own. Everything lives in refs or the tooltip
 * store, so interacting with the graph never re-renders the caller.
 */
export function useGraph({
  graphRef,
  pointPositions,
  links,
  setSelectedNode,
  initialConfig,
  names,
  focusMode,
  focusedNodeIndices,
  setFocusedNodeIndices,
  parentChildrenCacheRef,
  highlightPathToRoot,
}: UseGraphOptions) {
  /* -------------------------------------------------------------------------- */
  /* Core refs and state                                                        */
  /* -------------------------------------------------------------------------- */

  const graphInstance = useRef<Graph | null>(null);
  const linksRef = useRef<Float32Array>(links);

  const selectedIndexRef = useRef<number | null>(null);
  const highlightedIndicesRef = useRef<number[]>([]);
  const hoverIndexRef = useRef<number | null>(null);

  const namesCacheRef = useRef<Map<number, string>>(new Map());

  // Tooltip positions live in a store, not in state: they change on every zoom
  // frame and on pointer movement, and state here would re-render the caller.
  const tooltipStoreRef = useRef<TooltipStore | null>(null);
  if (!tooltipStoreRef.current) tooltipStoreRef.current = createTooltipStore();
  const tooltipStore = tooltipStoreRef.current;

  const highlightTokenRef = useRef(0);
  const selectionRequestRef = useRef(0);
  const searchIndicesRef = useRef<Set<number>>(new Set());
  const hoveredCardIndexRef = useRef<number | null>(null);

  const parentsByNode = useMemo(() => buildParentsByNode(links), [links]);

  // Focus mode and the path to root it derives, with their four refs private
  // to the hook that owns them.
  const { getFocusState, clearFocusPath } = useFocusMode({
    focusMode,
    focusedNodeIndices,
    highlightPathToRoot,
    parentsByNode,
  });

  const appContext = useContext(AppContext);
  const currentGraphUUID = appContext?.currentGraphUUID;
  const currentGraphUUIDRef = useRef<string | null>(currentGraphUUID ?? null);

  // Palette, point size and the masked opacities, with their four refs private
  // to the hook that owns them.
  const { getRenderConfig } = useRenderConfig(initialConfig);

  const getName = useCallback(
    (idx: number) => namesCacheRef.current.get(idx) ?? `Node ${idx}`,
    []
  );

  const hasPinnedTooltip = useCallback((index: number) => {
    return highlightedIndicesRef.current.includes(index);
  }, []);

  /** Pending animation frame for the tooltip recompute, owned by the two functions below. */
  const tooltipsRecomputeRafRef = useRef<number | null>(null);

  /* -------------------------------------------------------------------------- */
  /* Ref synchronization                                                        */
  /* -------------------------------------------------------------------------- */

  useEffect(() => {
    currentGraphUUIDRef.current = currentGraphUUID ?? null;
  }, [currentGraphUUID]);

  useEffect(() => {
    linksRef.current = links;
  }, [links]);

  useEffect(() => {
    const cache = namesCacheRef.current;
    cache.clear();
    if (names?.length) names.forEach((name, idx) => cache.set(idx, name));
  }, [names]);

  /* -------------------------------------------------------------------------- */
  /* Helpers                                                                    */
  /* -------------------------------------------------------------------------- */

  const recomputeTooltipsPositions = useCallback(() => {
    const g = graphInstance.current;
    const el = graphRef.current;

    if (!g || !el) {
      tooltipStore.setPinned([]);
      return;
    }

    // In focused mode, only show tooltips for focused nodes. Read once, not
    // inside the filter: this runs on every zoom frame.
    const { focusMode: tooltipFocusMode, focusedNodeIndices: tooltipFocused } =
      getFocusState();

    let indicesToShow = highlightedIndicesRef.current;
    if (tooltipFocusMode === "on") {
      indicesToShow = indicesToShow.filter((idx) => tooltipFocused.has(idx));
    }

    tooltipStore.setPinned(
      computePinnedTooltips(g, el, indicesToShow, getName)
    );
  }, [getFocusState, graphRef, getName, tooltipStore]);

  /**
   * Coalesces recompute requests to one per animation frame. Pointer moves and
   * zoom events both fire faster than frames.
   */
  const requestTooltipsRecompute = useCallback(() => {
    if (tooltipsRecomputeRafRef.current != null) return;
    tooltipsRecomputeRafRef.current = window.requestAnimationFrame(() => {
      tooltipsRecomputeRafRef.current = null;
      recomputeTooltipsPositions();
    });
  }, [recomputeTooltipsPositions]);

  /**
   * Drops a frame that has been scheduled but not run, for teardown.
   *
   * This exists so that nothing outside the scheduler touches the handle. The
   * drag bridge used to cancel the frame itself, which made the handle shared
   * state between two features and was the one thing blocking the bridge from
   * moving into its own hook.
   */
  const cancelTooltipsRecompute = useCallback(() => {
    if (tooltipsRecomputeRafRef.current != null) {
      cancelAnimationFrame(tooltipsRecomputeRafRef.current);
      tooltipsRecomputeRafRef.current = null;
    }
  }, []);

  const updateHoverTooltipPosition = useCallback(
    (index: number, pointPos?: [number, number]) => {
      const g = graphInstance.current;
      const el = graphRef.current;
      if (!g || !el) return;

      const tt = computeHoverTooltip(g, el, index, getName, pointPos);
      if (!tt) return;

      tooltipStore.setHover(tt);
    },
    [graphRef, getName, tooltipStore]
  );

  /* -------------------------------------------------------------------------- */
  /* Graph view controls                                                        */
  /* -------------------------------------------------------------------------- */

  const fitView = useCallback(() => {
    const g = graphInstance.current;
    g?.fitView();
    g?.render();
    recomputeTooltipsPositions();
  }, [recomputeTooltipsPositions]);

  /* -------------------------------------------------------------------------- */
  /* Coloring logic                                                             */
  /* -------------------------------------------------------------------------- */

  const applyColors = useCallback(
    async (
      selectedIndices: number[],
      parents: number[],
      children: number[],
      opts?: { zoomToSelected?: boolean }
    ) => {
      const g = graphInstance.current;
      if (!g) return;

      highlightedIndicesRef.current = applyGraphColors({
        g,
        links: linksRef.current,
        ...getRenderConfig(),
        selectedIndices,
        parents,
        children,
        searchSet: searchIndicesRef.current,
        hoveredCardIndex: hoveredCardIndexRef.current,
        ...getFocusState(),
      });

      const hoverIdx = hoverIndexRef.current;
      if (hoverIdx != null && highlightedIndicesRef.current.includes(hoverIdx)) {
        hoverIndexRef.current = null;
        tooltipStore.setHover(null);
      }

      const zoomToSelected = opts?.zoomToSelected ?? false;

      if (zoomToSelected && selectedIndices.length > 0) {
        const zoomDuration = 700;
        const zoomScale = 30;

        tooltipStore.setPinned([]);

        const token = ++highlightTokenRef.current;

        g.zoomToPointByIndex(selectedIndices[0], zoomDuration, zoomScale);
        g.render();

        await sleep(zoomDuration);
        if (token !== highlightTokenRef.current) return;

        recomputeTooltipsPositions();
      } else {
        g.render();
        recomputeTooltipsPositions();
      }
    },
    [getFocusState, getRenderConfig, recomputeTooltipsPositions, tooltipStore]
  );

  // Trigger color re-application when focused nodes or focus mode changes
  useEffect(() => {
    const g = graphInstance.current;
    if (!g) return;

    const selectedIndex = selectedIndexRef.current;
    const selectedIndices = selectedIndex !== null ? [selectedIndex] : [];

    const { parents, children } = computeParentsChildren(
      selectedIndices,
      linksRef.current
    );

    void applyColors(selectedIndices, parents, children, { zoomToSelected: false });
  }, [
    focusedNodeIndices,
    focusMode,
    highlightPathToRoot,
    applyColors,
  ]);

  useEffect(() => {
    const g = graphInstance.current;
    if (!g) return;

    const selectedIndex = selectedIndexRef.current;
    const selectedIndices = selectedIndex !== null ? [selectedIndex] : [];

    const { parents, children } = computeParentsChildren(
      selectedIndices,
      linksRef.current
    );

    void applyColors(selectedIndices, parents, children, { zoomToSelected: false });
  }, [
    initialConfig?.colors?.default,
    initialConfig?.colors?.parent,
    initialConfig?.colors?.child,
    initialConfig?.colors?.selected,
    initialConfig?.colors?.hover,
    initialConfig?.colors?.search,
    initialConfig?.colors?.background,
    initialConfig?.pointSize,
    initialConfig?.maskedPointOpacity,
    initialConfig?.maskedLinkOpacity,
    applyColors,
  ]);

  /* -------------------------------------------------------------------------- */
  /* Node selection                                                             */
  /* -------------------------------------------------------------------------- */

  const clearSelection = useCallback(() => {
    selectionRequestRef.current += 1;
    setSelectedNode(null);
    selectedIndexRef.current = null;
    highlightedIndicesRef.current = [];
    tooltipStore.setPinned([]);

    const { parents, children } = computeParentsChildren([], linksRef.current);
    void applyColors([], parents, children, { zoomToSelected: false });
  }, [applyColors, setSelectedNode, tooltipStore]);

  const selectNodeByIndex = useCallback(
    async (index?: number, options?: { zoom?: boolean }) => {
      const zoom = options?.zoom ?? true;

      if (index === undefined || index === null) {
        clearSelection();
        return;
      }

      const uuid = currentGraphUUIDRef.current;
      if (!uuid) {
        console.error("No current graph uuid set");
        return;
      }

      const request = ++selectionRequestRef.current;
      try {
        const data = await fetchNodeData(uuid, index);
        if (request !== selectionRequestRef.current || uuid !== currentGraphUUIDRef.current) return;

        setSelectedNode({
          index,
          ...data,
          name: data.name ?? `Node ${index}`,
        });

        selectedIndexRef.current = index;

        if (data.name) {
          namesCacheRef.current.set(index, data.name);
        }

        const { parents, children } = computeParentsChildren(
          [index],
          linksRef.current
        );

        await applyColors([index], parents, children, { zoomToSelected: zoom });
      } catch (err) {
        console.error("Node fetch error:", err);
      }
    },
    [applyColors, clearSelection, setSelectedNode]
  );

  const highlightResultHover = useCallback(
    async (index?: number) => {
      hoveredCardIndexRef.current = index ?? null;

      const selectedIndex = selectedIndexRef.current;
      const selectedIndices = selectedIndex !== null ? [selectedIndex] : [];

      const { parents, children } = computeParentsChildren(
        selectedIndices,
        linksRef.current
      );

      await applyColors(selectedIndices, parents, children, {
        zoomToSelected: false,
      });
    },
    [applyColors]
  );

  const highlightSearchResults = useCallback(
    async (indices: number[]) => {
      searchIndicesRef.current = new Set(indices);

      const selectedIndex = selectedIndexRef.current;
      const selectedIndices = selectedIndex !== null ? [selectedIndex] : [];

      const { parents, children } = computeParentsChildren(
        selectedIndices,
        linksRef.current
      );

      await applyColors(selectedIndices, parents, children, {
        zoomToSelected: false,
      });
    },
    [applyColors]
  );

 /* -------------------------------------------------------------------------- */
/* Tooltip -> Cosmos native drag bridge (start on 2-3px move)                  */
/* -------------------------------------------------------------------------- */

  // Dragging a node by its tooltip: seven refs and a hundred and forty lines
  // of replayed mouse events, all private to their own hook now.
  const { startDragFromTooltip, isDragActive, notifyCosmosDragStarted } =
    useTooltipDragBridge({
      graphRef,
      graphInstance,
      requestTooltipsRecompute,
      cancelTooltipsRecompute,
      recomputeTooltipsPositions,
    });
  /* -------------------------------------------------------------------------- */
  /* Graph initialization                                                       */
  /* -------------------------------------------------------------------------- */

  useEffect(() => {
    if (!graphRef.current) return;

    const config: GraphConfig = {
      spaceSize: 8192,
      backgroundColor: getRenderConfig().colors.background,
      pointDefaultSize: initialConfig?.pointSize ?? 1,
      pointGreyoutOpacity: 0.1,
      linkDefaultWidth: 0.8,
      linkDefaultColor: "#a1a1a1",
      linkDefaultArrows: true,
      curvedLinks: false,
      renderHoveredPointRing: false,
      enableDrag: true,
      enableZoom: true,
      simulationLinkSpring: 0,
      simulationRepulsion: 0,
      simulationGravity: 0,
      simulationDecay: 0,

      onClick: (index) => {
        if (index === null || index === undefined) {
          selectNodeByIndex(undefined);
          return;
        }

        const clickFocus = getFocusState();
        if (clickFocus.focusMode === "on") {
          if (clickFocus.focusedNodeIndices.has(index)) {
            selectNodeByIndex(index, { zoom: false });
          } else {
            void addToFocusedNodes(index);
          }

          return;
        }

        selectNodeByIndex(index, { zoom: false });
      },

      onPointMouseOver: (index, pointPos) => {
        const g = graphInstance.current;
        const el = graphRef.current;
        if (!g || !el) return;

        // Ignore hover UI updates while tooltip drag is active
        if (isDragActive()) return;

        if (index == null || !pointPos) {
          hoverIndexRef.current = null;
          tooltipStore.setHover(null);
          return;
        }

        const hoverFocus = getFocusState();
        if (
          hoverFocus.focusMode === "on" &&
          !hoverFocus.focusedNodeIndices.has(index)
        ) {
          hoverIndexRef.current = null;
          tooltipStore.setHover(null);
          return;
        }

        if (hasPinnedTooltip(index)) {
          hoverIndexRef.current = null;
          tooltipStore.setHover(null);
          return;
        }

        if (hoverIndexRef.current === index) return;
        hoverIndexRef.current = index;

        updateHoverTooltipPosition(index, pointPos as [number, number]);
      },

      onPointMouseOut: () => {
        hoverIndexRef.current = null;
        tooltipStore.setHover(null);
      },

      onZoom: () => recomputeTooltipsPositions(),
      onZoomEnd: () => recomputeTooltipsPositions(),

      onDragStart: () => {
        notifyCosmosDragStarted();
      },

      onDrag: () => {
        requestTooltipsRecompute();

        const hoverIdx = hoverIndexRef.current;
        if (hoverIdx == null) return;

        if (hasPinnedTooltip(hoverIdx)) {
          hoverIndexRef.current = null;
          tooltipStore.setHover(null);
          return;
        }

        updateHoverTooltipPosition(hoverIdx);
      },

      onDragEnd: () => {
        recomputeTooltipsPositions();
      },
    };

    const container = graphRef.current;
    const canvasesBeforeInit = new Set(container.querySelectorAll("canvas"));

    graphInstance.current = new Graph(container, config);

    // destroy() drops the WebGL context but leaves the canvas Cosmos added,
    // so a remount would stack a dead canvas over the live one. React puts
    // no canvas in this container, so anything new here is ours to remove.
    const canvasesCreatedByCosmos = Array.from(
      container.querySelectorAll("canvas")
    ).filter((canvas) => !canvasesBeforeInit.has(canvas));

    return () => {
      highlightTokenRef.current++;
      graphInstance.current?.destroy?.();
      graphInstance.current = null;
      canvasesCreatedByCosmos.forEach((canvas) => canvas.remove());
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []); // init only once

  /* -------------------------------------------------------------------------- */
  /* Live config updates                                                        */
  /* -------------------------------------------------------------------------- */

  useEffect(() => {
    const g = graphInstance.current;
    if (!g) return;

    g.setConfigPartial({
      pointDefaultSize: initialConfig?.pointSize ?? 1,
      backgroundColor: getRenderConfig().colors.background,
      enableZoom: true,
    });

    g.render();
  }, [getRenderConfig, initialConfig?.pointSize, initialConfig?.colors?.background]);

  /* -------------------------------------------------------------------------- */
  /* Data updates                                                               */
  /* -------------------------------------------------------------------------- */

  useEffect(() => {
    const g = graphInstance.current;
    if (!g || !pointPositions || !links) return;

    g.setPointPositions(pointPositions);
    g.setLinks(links);
    g.render();

    const selectedIndex = selectedIndexRef.current;
    const selectedIndices = selectedIndex !== null ? [selectedIndex] : [];

    const { parents, children } = computeParentsChildren(
      selectedIndices,
      linksRef.current
    );

    void applyColors(selectedIndices, parents, children, { zoomToSelected: false });
  }, [pointPositions, links, applyColors]);

  const addToFocusedNodes = useCallback(
    (index: number) => {
      if (!setFocusedNodeIndices) return;

      try {
        setFocusedNodeIndices((prev) => {
          if (prev.has(index)) return prev;
          const newSet = new Set(prev);
          newSet.add(index);
          return newSet;
        });
      } catch (err) {
        console.error("Error adding to focused nodes:", err);
      }
    },
    [setFocusedNodeIndices]
  );

  const removeFromFocusedNodes = useCallback(
    (index: number) => {
      if (!setFocusedNodeIndices) return;

      setFocusedNodeIndices((prev) => {
        const newSet = new Set(prev);
        newSet.delete(index);
        return newSet;
      });

      // Also remove from cache
      if (parentChildrenCacheRef) {
        parentChildrenCacheRef.current.delete(index);
      }

      if (selectedIndexRef.current === index) {
        clearSelection();
      }
    },
    [setFocusedNodeIndices, parentChildrenCacheRef, clearSelection]
  );

  const clearFocusedNodes = useCallback(() => {
    if (!setFocusedNodeIndices) return;
    setFocusedNodeIndices(new Set());
    if (parentChildrenCacheRef) {
      parentChildrenCacheRef.current.clear();
    }
  }, [setFocusedNodeIndices, parentChildrenCacheRef]);

  const resetGraphInteraction = useCallback(() => {
    clearSelection();
    clearFocusedNodes();
    highlightTokenRef.current += 1;
    searchIndicesRef.current = new Set();
    hoveredCardIndexRef.current = null;
    hoverIndexRef.current = null;
    clearFocusPath();
    tooltipStore.setHover(null);
  }, [clearFocusPath, clearSelection, clearFocusedNodes, tooltipStore]);

  return {
    resetGraphInteraction,
    fitView,
    selectNodeByIndex,
    tooltipStore,
    highlightSearchResults,
    highlightResultHover,
    startDragFromTooltip,
    addToFocusedNodes,
    removeFromFocusedNodes,
    clearFocusedNodes,
  };
}
