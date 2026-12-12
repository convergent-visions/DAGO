import React from "react";
import type { CommentItem } from "./useComments";
import { errMessage } from "../utils/errors";
import {
  readGraphHashFromUrl,
  setGraphHashInUrl,
  clearHashInUrl,
} from "../graph/url";
import { useGraphGroups } from "./useGraphGroups";
import { useGraphExport } from "./useGraphExport";
import { useGraphSave } from "./useGraphSave";
import { useGraphDbPicker } from "./useGraphDbPicker";
import type { GraphNode } from "../graph/types";
import type { GraphDataApi } from "./useGraphData";
import {
  loadGraphByHash,
  loadGraphFromJson,
  makeGraphStructure,
  recomputeLayout as recomputeLayoutApi,
  changeCategory as changeCategoryApi,
  type LayoutType,
  type LayoutOverrides,
  type LoadedGraph,
  type GraphProgressEvent,
} from "../graph/api/graphs";

/**
 * Loads a graph into the app, from every source the UI offers: a file, a
 * pasted hash, a link, the database, or a layout recomputed with new settings.
 *
 * It does not own the loaded graph. `graphData` does, and this hook writes
 * through it, which is what keeps one load path from leaving the geometry,
 * the labels and the hash disagreeing with each other.
 */
export function useGraphLoader(params: {
  /** Owner of the loaded graph. This hook reads it and writes through it. */
  graphData: GraphDataApi;

  setCurrentGraphUUID: (uuid: string | null) => void;
  setSelectedNode: (n: GraphNode | null) => void;

  favorites: number[];
  comments: CommentItem[];
  setFavoritesFromGraph: (indices: number[]) => void;
  clearFavorites: () => void;
  setCommentsFromGraph: (items: CommentItem[]) => void;

  fitView: () => void;

  // sync helpers
  markSyncInitialized: (v: boolean) => void;
  setPrevFromLoaded: (favs: number[], comments: CommentItem[]) => void;

  currentGraphUUID: string | null;
  onGraphLoaded?: () => void;
}) {
  const {
    setCurrentGraphUUID,
    setSelectedNode,
    favorites,
    comments,
    setFavoritesFromGraph,
    clearFavorites,
    setCommentsFromGraph,
    fitView,
    markSyncInitialized,
    setPrevFromLoaded,
    currentGraphUUID,
    onGraphLoaded,
  } = params;

  // Destructured rather than used as params.graphData.x: the hook returns a
  // fresh object every render, so depending on it would break the stability of
  // every callback below. The individual setters and applyGraphData are stable.
  const {
    applyGraphData,
    setCurrentGraphHash,
    setPointPositions,
    setInitialLayout,
    setLinks,
    setNodeNames,
  } = params.graphData;

  const [loading, setLoading] = React.useState(false);
  const [loadingMessage, setLoadingMessage] = React.useState("Loading graph...");


  const [layoutOverrides, setLayoutOverrides] = React.useState<LayoutOverrides>({});

  const [categories, setCategories] = React.useState<string[] | null>(null);
  const [currentCategory, setCurrentCategory] = React.useState<string | null>(null);


  /**
   * Pushes a freshly loaded graph into every piece of state that describes it,
   * then tells the caller a graph arrived.
   *
   * Memoized so the loaders below can depend on it and keep their own
   * identities. That works only because every value it closes over is stable:
   * the setters are useState setters or zustand actions, and MainApp passes
   * onGraphLoaded as a useCallback.
   */
  const applyLoadedGraph = React.useCallback(
    (data: LoadedGraph, options?: { urlHash?: string | null; fit?: boolean }) => {
      setCurrentGraphUUID(data.uuid);
      applyGraphData(data);
      setSelectedNode(null);

      setCategories(data.categories ?? null);
      setCurrentCategory(data.current_category ?? null);
      setLayoutOverrides(data.layout_overrides ?? {});

      // favorites/comments from graph
      if (data.config) {
        if (Array.isArray(data.config.favorites)) setFavoritesFromGraph(data.config.favorites);
        else clearFavorites();

        if (Array.isArray(data.config.comments)) setCommentsFromGraph(data.config.comments);
        else setCommentsFromGraph([]);
      } else {
        clearFavorites();
        setCommentsFromGraph([]);
      }

      const loadedFavs = Array.isArray(data.config?.favorites) ? data.config!.favorites! : [];
      const loadedComments = Array.isArray(data.config?.comments) ? data.config!.comments! : [];

      setPrevFromLoaded(loadedFavs, loadedComments);
      markSyncInitialized(Boolean(data.graph_hash));

      if (options?.urlHash) setGraphHashInUrl(options.urlHash);
      else clearHashInUrl();

      if (options?.fit) setTimeout(() => fitView(), 100);
      // notify caller that a graph has been loaded
      try {
        onGraphLoaded?.();
      } catch {
        // ignore
      }
    },
    [
      setCurrentGraphUUID,
      applyGraphData,
      setSelectedNode,
      setFavoritesFromGraph,
      clearFavorites,
      setCommentsFromGraph,
      setPrevFromLoaded,
      markSyncInitialized,
      fitView,
      onGraphLoaded,
    ]
  );

  // auto-load by ?g=
  const autoLoadStartedRef = React.useRef(false);
  React.useEffect(() => {
    // Once per page load, a remount must not open a second backend session.
    if (autoLoadStartedRef.current) return;
    autoLoadStartedRef.current = true;

    const g = readGraphHashFromUrl();
    if (!g) return;

    setLoading(true);
    loadGraphByHash(g)
      .then((data) => applyLoadedGraph(data, { urlHash: g, fit: true }))
      .catch((e) => {
        console.error(errMessage(e, "Failed to load graph from link."));
      })
      .finally(() => setLoading(false));
  }, [applyLoadedGraph]);

  // load by hash modal
  const handleLoadByHash = React.useCallback(async (hash: string) => {
    try {
      const data = await loadGraphByHash(hash.trim());
      applyLoadedGraph(data, { urlHash: hash.trim(), fit: true });
    } catch (e) {
      throw new Error(errMessage(e, "Graph not found for the given hash."));
    }
  }, [applyLoadedGraph]);

  // Both are independent of the loading machinery and are composed in rather
  // than merged, so this hook's callers see exactly the same surface.
  const groupsApi = useGraphGroups();
  const exportApi = useGraphExport(currentGraphUUID);
  const dbPickerApi = useGraphDbPicker({
    graphData: params.graphData,
    applyLoadedGraph,
    fitView,
    markSyncInitialized,
  });
  const saveApi = useGraphSave({
    graphData: params.graphData,
    currentGraphUUID,
    favorites,
    comments,
  });

  // file helpers
  const jsonHasLayout = React.useCallback((file: File): Promise<boolean> => {
    return new Promise((resolve) => {
      const reader = new FileReader();

      reader.onload = () => {
        try {
          const text = reader.result as string;
          const data = JSON.parse(text);

          const vertices = data?.vertices;
          const numVertices = data?.num_of_vertices;

          if (!Array.isArray(vertices) || typeof numVertices !== "number") {
            resolve(false);
            return;
          }

          const hasLayout = vertices.every((vertex) => {
            const pos = (vertex as { pos?: unknown } | null)?.pos;
            return (
              Array.isArray(pos) &&
              pos.length === 2 &&
              typeof pos[0] === "number" &&
              typeof pos[1] === "number"
            );
          });

          resolve(hasLayout);
        } catch {
          resolve(false);
        }
      };

      reader.onerror = () => resolve(false);
      reader.readAsText(file);
    });
  }, []);

  const loadJsonGraph = React.useCallback(async (file: File, layoutType: LayoutType) => {
    setLoading(true);
    try {
      const data = await loadGraphFromJson(file, layoutType);
      applyLoadedGraph(data, { fit: true });
      return Boolean(data.fallback_used);
    } catch (e) {
      throw new Error(errMessage(e, "Unexpected error while loading JSON graph."));
    } finally {
      setLoading(false);
    }
  }, [applyLoadedGraph]);

  const uploadFileWithNamespace = React.useCallback(
    async (file: File, namespace: string, layoutType: LayoutType) => {
      setLoading(true);
      setLoadingMessage("Starting graph build...");
      let radialFallback = false;
      try {
        const data = await makeGraphStructure(
          file,
          namespace,
          layoutType,
          ({ stage, message }: GraphProgressEvent) => {
            if (stage === "layout_fallback") {
              radialFallback = true;
              return;
            }

            setLoadingMessage(message);
          }
        );
        applyLoadedGraph(data, { fit: true });
        return radialFallback;
      } catch (e) {
        throw new Error(errMessage(e, "Upload error"));
      } finally {
        setLoading(false);
        setLoadingMessage("Loading graph...");
      }
    },
    [applyLoadedGraph]
  );

  const recomputeCurrentLayout = React.useCallback(
    async (layoutType: LayoutType, overrides?: LayoutOverrides) => {
      if (!currentGraphUUID) {
        throw new Error("No graph loaded, cannot change layout.");
      }

      setLoading(true);
      try {
        const data = await recomputeLayoutApi(currentGraphUUID, layoutType, overrides);
        setLayoutOverrides(data.layout_overrides ?? {});
        setPointPositions(new Float32Array(data.canvas_positions));
        setInitialLayout(new Float32Array(data.canvas_positions));
        setLinks(new Float32Array(data.links));
        setSelectedNode(null);
        if (Array.isArray(data.names)) setNodeNames(data.names);
        setTimeout(() => fitView(), 100);
        return Boolean(data.fallback_used);
      } catch (e) {
        throw new Error(errMessage(e, "Failed to recompute layout."));
      } finally {
        setLoading(false);
      }
    },
    [currentGraphUUID, fitView, setInitialLayout, setLinks, setNodeNames, setPointPositions, setSelectedNode]
  );

  const changeCurrentCategory = React.useCallback(
    async (category: string, layoutType: LayoutType, overrides?: LayoutOverrides) => {
      if (!currentGraphUUID) {
        throw new Error("No graph loaded, cannot change category.");
      }

      setLoading(true);
      try {
        const data = await changeCategoryApi(currentGraphUUID, category, layoutType, overrides);

        // The new ontology has different node indices.
        setCurrentGraphHash(null);
        clearHashInUrl();
        markSyncInitialized(false);
        setPrevFromLoaded([], []);
        clearFavorites();
        setCommentsFromGraph([]);

        setLayoutOverrides(data.layout_overrides ?? {});
        setPointPositions(new Float32Array(data.canvas_positions));
        setInitialLayout(new Float32Array(data.canvas_positions));
        setLinks(new Float32Array(data.links));
        setSelectedNode(null);
        if (Array.isArray(data.names)) setNodeNames(data.names);
        setCurrentCategory(data.category);
        onGraphLoaded?.();
        setTimeout(() => fitView(), 100);
        return Boolean(data.fallback_used);
      } catch (e) {
        throw new Error(errMessage(e, "Failed to change category."));
      } finally {
        setLoading(false);
      }
    },
    [currentGraphUUID, fitView, setInitialLayout, setLinks, setNodeNames, setPointPositions, setSelectedNode, setCurrentGraphHash, markSyncInitialized, setPrevFromLoaded, clearFavorites, setCommentsFromGraph, onGraphLoaded]
  );

  // export / analyze
  return {
    // state
    loading,
    loadingMessage,

    ...groupsApi,

    ...dbPickerApi,

    handleLoadByHash,

    categories,
    currentCategory,
    layoutOverrides,

    ...saveApi,

    // file ops
    jsonHasLayout,
    loadJsonGraph,
    uploadFileWithNamespace,
    recomputeCurrentLayout,
    changeCurrentCategory,

    // export/analyze
    ...exportApi,
  };
}
