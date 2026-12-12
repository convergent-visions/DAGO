import React from "react";
import type { CommentItem } from "./useComments";
import { errMessage } from "../utils/errors";
import type { GraphNode } from "../graph/types";
import type { GraphColors } from "../graph/types";
import {
  getGroups,
  getGraphsInGroup,
  deleteGraphFromGroup,
  type GroupInfo,
  type GraphListItem,
} from "../graph/api/groups";
import {
  loadGraphByHash,
  loadGraphFromJson,
  makeGraphStructure,
  recomputeLayout as recomputeLayoutApi,
  changeCategory as changeCategoryApi,
  saveGraphToDb,
  exportGraph,
  analyzeGraph,
  type LayoutType,
  type LayoutOverrides,
  type LoadedGraph,
  type GraphProgressEvent,
  type SaveGraphBody,
} from "../graph/api/graphs";

type GraphConfig = {
  pointSize: number;
  colors: GraphColors;
  maskedPointOpacity: number;
  maskedLinkOpacity: number;
};

/**
 * The slice of the File System Access API this module uses. lib.dom does not
 * declare it, and Firefox and Safari do not implement it, hence the fallback
 * branch in saveBlobToFile.
 */
type SaveFilePickerWindow = Window & {
  showSaveFilePicker?: (options: {
    suggestedName?: string;
    types?: Array<{ description: string; accept: Record<string, string[]> }>;
  }) => Promise<{
    createWritable: () => Promise<{
      write: (data: Blob) => Promise<void>;
      close: () => Promise<void>;
    }>;
  }>;
};

async function saveBlobToFile(blob: Blob, filename: string, description: string, accept: Record<string, string[]>) {
  const picker = window as SaveFilePickerWindow;

  if (picker.showSaveFilePicker) {
    const opts = {
      suggestedName: filename,
      types: [{ description, accept }],
    };
    const handle = await picker.showSaveFilePicker(opts);
    const writable = await handle.createWritable();
    await writable.write(blob);
    await writable.close();
  } else {
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    URL.revokeObjectURL(url);
  }
}

export function useGraphLoader(params: {
  // state setters from MainApp
  setCurrentGraphUUID: (uuid: string | null) => void;
  setCurrentGraphHash: (hash: string | null) => void;

  setPointPositions: (p: Float32Array) => void;
  setInitialLayout: (p: Float32Array) => void;
  setLinks: (l: Float32Array) => void;
  setSelectedNode: (n: GraphNode | null) => void;
  setNodeNames: (names: string[] | null) => void;

  graphConfig: GraphConfig;
  setGraphConfig: React.Dispatch<React.SetStateAction<GraphConfig>>;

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
  currentGraphHash: string | null;
  onGraphLoaded?: () => void;
}) {
  const {
    setCurrentGraphUUID,
    setCurrentGraphHash,
    setPointPositions,
    setInitialLayout,
    setLinks,
    setSelectedNode,
    setNodeNames,
    graphConfig,
    setGraphConfig,
    favorites,
    comments,
    setFavoritesFromGraph,
    clearFavorites,
    setCommentsFromGraph,
    fitView,
    markSyncInitialized,
    setPrevFromLoaded,
    currentGraphUUID,
    currentGraphHash,
    onGraphLoaded,
  } = params;

  const [loading, setLoading] = React.useState(false);
  const [loadingMessage, setLoadingMessage] = React.useState("Loading graph...");

  const [groups, setGroups] = React.useState<GroupInfo[]>([]);
  const [groupsLoading, setGroupsLoading] = React.useState(false);
  const [groupsError, setGroupsError] = React.useState<string | null>(null);

  const [graphList, setGraphList] = React.useState<GraphListItem[]>([]);
  const [graphListOpen, setGraphListOpen] = React.useState(false);
  // Credentials of the group the open list belongs to. Deleting needs them and
  // we do not want to ask for the password again for every graph.
  const activeGroup = React.useRef<{ name: string; password: string } | null>(null);

  const [loadFromDbError, setLoadFromDbError] = React.useState<string | null>(null);
  const [loadFromDbLoading, setLoadFromDbLoading] = React.useState(false);

  const [saveModalHash, setSaveModalHash] = React.useState<string | null>(null);
  const [saveModalExpiresInDays, setSaveModalExpiresInDays] = React.useState<
    number | null
  >(null);
  const [saveModalError, setSaveModalError] = React.useState<string | null>(null);
  const [saveModalLoading, setSaveModalLoading] = React.useState(false);

  const [layoutOverrides, setLayoutOverrides] = React.useState<LayoutOverrides>({});

  const [categories, setCategories] = React.useState<string[] | null>(null);
  const [currentCategory, setCurrentCategory] = React.useState<string | null>(null);

  const setGraphHashInUrl = React.useCallback((hash: string) => {
    const url = new URL(window.location.href);
    url.searchParams.set("g", hash);
    window.history.replaceState(null, "", url.toString());
  }, []);

  const clearHashInUrl = React.useCallback(() => {
    const url = new URL(window.location.href);
    url.searchParams.delete("g");
    url.hash = "";
    window.history.replaceState(null, "", url.toString());
  }, []);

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
      setCurrentGraphHash(data.graph_hash ?? null);

      setPointPositions(new Float32Array(data.canvas_positions));
      setInitialLayout(new Float32Array(data.canvas_positions));
      setLinks(new Float32Array(data.links));
      setSelectedNode(null);

      setNodeNames(data.names ? data.names : null);
      setCategories(data.categories ?? null);
      setCurrentCategory(data.current_category ?? null);
      setLayoutOverrides(data.layout_overrides ?? {});

      setGraphConfig((prev) => ({
        ...prev,
        pointSize: data.config?.point_size ?? prev.pointSize,
      }));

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
      setCurrentGraphHash,
      setPointPositions,
      setInitialLayout,
      setLinks,
      setSelectedNode,
      setNodeNames,
      setGraphConfig,
      setFavoritesFromGraph,
      clearFavorites,
      setCommentsFromGraph,
      setPrevFromLoaded,
      markSyncInitialized,
      setGraphHashInUrl,
      clearHashInUrl,
      fitView,
      onGraphLoaded,
    ]
  );

  // groups
  const fetchGroups = React.useCallback(async () => {
    try {
      setGroupsLoading(true);
      setGroupsError(null);
      const data = await getGroups();
      setGroups(data);
    } catch (e) {
      setGroupsError(errMessage(e, "Unexpected error while loading groups."));
      throw e;
    } finally {
      setGroupsLoading(false);
    }
  }, []);

  // auto-load by ?g=
  const autoLoadStartedRef = React.useRef(false);
  React.useEffect(() => {
    // Once per page load, a remount must not open a second backend session.
    if (autoLoadStartedRef.current) return;
    autoLoadStartedRef.current = true;

    const params = new URLSearchParams(window.location.search);
    const byQuery = params.get("g");
    const byHash = window.location.hash ? window.location.hash.slice(1) : null;
    const g = byQuery || byHash;
    if (!g) return;

    setLoading(true);
    loadGraphByHash(g)
      .then((data) => applyLoadedGraph(data, { urlHash: g, fit: true }))
      .catch((e) => {
        console.error(errMessage(e, "Failed to load graph from link."));
      })
      .finally(() => setLoading(false));
  }, [applyLoadedGraph]);

  // load from DB (group)
  const handleLoadFromDbSubmit = React.useCallback(
    async (groupName: string, password: string) => {
      try {
        setLoadFromDbLoading(true);
        setLoadFromDbError(null);

        const list = await getGraphsInGroup(groupName, password);

        if (!list.length) {
          setLoadFromDbError("No graphs in this group.");
          return;
        }

        activeGroup.current = { name: groupName, password };
        setGraphList(list);
        setGraphListOpen(true);
      } catch (e) {
        const msg = errMessage(e, "Unexpected error while loading graphs from DB.");
        setLoadFromDbError(msg);
        throw new Error(msg);
      } finally {
        setLoadFromDbLoading(false);
      }
    },
    []
  );

  const handleSelectGraphFromDb = React.useCallback(
    async (graphId: string) => {
      try {
        setLoadFromDbLoading(true);
        setLoadFromDbError(null);

        const data = await loadGraphByHash(graphId.trim());
        applyLoadedGraph(data, { urlHash: graphId.trim(), fit: true });
        setGraphListOpen(false);
        setTimeout(() => fitView(), 100);
      } catch (e) {
        const msg = errMessage(e, "Failed to load graph from database.");
        setLoadFromDbError(msg);
        throw new Error(msg);
      } finally {
        setLoadFromDbLoading(false);
      }
    },
    [fitView, applyLoadedGraph]
  );

  const handleDeleteGraphFromDb = React.useCallback(
    async (graphId: string) => {
      const group = activeGroup.current;
      if (!group) {
        throw new Error("Open the group again to delete graphs from it.");
      }

      await deleteGraphFromGroup(graphId, group.name, group.password);

      const remaining = graphList.filter((g) => g.id !== graphId);
      setGraphList(remaining);
      if (!remaining.length) setGraphListOpen(false);

      // The graph stays on the canvas, it just has nowhere to save to anymore.
      // Dropping the hash also stops the annotation sync from retrying.
      if (currentGraphHash === graphId) {
        setCurrentGraphHash(null);
        markSyncInitialized(false);
        clearHashInUrl();
      }
    },
    [
      graphList,
      currentGraphHash,
      setCurrentGraphHash,
      markSyncInitialized,
      clearHashInUrl,
    ]
  );

  // load by hash modal
  const handleLoadByHash = React.useCallback(async (hash: string) => {
    try {
      const data = await loadGraphByHash(hash.trim());
      applyLoadedGraph(data, { urlHash: hash.trim(), fit: true });
    } catch (e) {
      throw new Error(errMessage(e, "Graph not found for the given hash."));
    }
  }, [applyLoadedGraph]);

  // save to db (prepare base body)
  const handleSaveToDb = React.useCallback(
    async (groupName?: string, password?: string) => {
      try {
        setSaveModalLoading(true);
        setSaveModalError(null);
        setSaveModalHash(null);

        const body: SaveGraphBody = {
          canvas_positions: [],
          links: [],
          graph_hash: currentGraphHash,
          point_size: graphConfig?.pointSize ?? null,
          favorites,
          comments,
        };

        if (groupName && password) {
          body.group_name = groupName;
          body.group_password = password;
        }

        return body;
      } finally {
        setSaveModalLoading(false);
      }
    },
    [comments, currentGraphHash, favorites, graphConfig?.pointSize]
  );

  const saveGraph = React.useCallback(
    async (body: SaveGraphBody) => {
      setSaveModalLoading(true);
      setSaveModalError(null);
      setSaveModalHash(null);
      setSaveModalExpiresInDays(null);
      try {
        const { hash, expires_in_days } = await saveGraphToDb(currentGraphUUID, body);
        setCurrentGraphHash(hash);
        setSaveModalHash(hash);
        setSaveModalExpiresInDays(expires_in_days);
        setGraphHashInUrl(hash);
        return hash;
      } catch (e) {
        const msg = errMessage(e, "Failed to save the graph to the database.");
        setSaveModalError(msg);
        throw new Error(msg);
      } finally {
        setSaveModalLoading(false);
      }
    },
    [currentGraphUUID, setCurrentGraphHash, setGraphHashInUrl]
  );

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
    [currentGraphUUID, fitView, setInitialLayout, setLinks, setNodeNames, setPointPositions, setSelectedNode, setCurrentGraphHash, clearHashInUrl, markSyncInitialized, setPrevFromLoaded, clearFavorites, setCommentsFromGraph, onGraphLoaded]
  );

  // export / analyze
  const handleExport = React.useCallback(async () => {
    if (!currentGraphUUID) {
      throw new Error("No graph loaded, cannot export.");
    }

    try {
      const data = await exportGraph(currentGraphUUID);
      const blob = new Blob([JSON.stringify(data, null, 2)], { type: "application/json" });
      await saveBlobToFile(blob, "graph-data.json", "JSON Files", { "application/json": [".json"] });
    } catch (e) {
      throw new Error(errMessage(e, "Failed to export graph from backend."));
    }
  }, [currentGraphUUID]);

  const handleExportHtml = React.useCallback(async () => {
    if (!currentGraphUUID) {
      throw new Error("No graph loaded, cannot export.");
    }

    try {
      const data = await exportGraph(currentGraphUUID);
      // Loaded on demand: this module inlines the whole cosmos bundle
      // (~300 kB) as a string and only the export needs it.
      const { buildStandaloneGraphHtml } = await import(
        "../graph/export/buildStandaloneHtml"
      );
      const html = buildStandaloneGraphHtml(data);
      const blob = new Blob([html], { type: "text/html" });
      const filename = `${(data.name || "graph").replace(/[^a-z0-9_-]+/gi, "_")}.html`;
      await saveBlobToFile(blob, filename, "HTML Files", { "text/html": [".html"] });
    } catch (e) {
      throw new Error(errMessage(e, "Failed to export graph as HTML."));
    }
  }, [currentGraphUUID]);

  const handleAnalyze = React.useCallback(async () => {
    try {
      return await analyzeGraph(currentGraphUUID);
    } catch (e) {
      throw new Error(errMessage(e, "Analyze failed."));
    }
  }, [currentGraphUUID]);

  return {
    // state
    loading,
    loadingMessage,

    groups,
    groupsLoading,
    groupsError,
    fetchGroups,

    graphList,
    graphListOpen,
    setGraphListOpen,

    loadFromDbError,
    loadFromDbLoading,
    handleLoadFromDbSubmit,
    handleSelectGraphFromDb,
    handleDeleteGraphFromDb,

    handleLoadByHash,

    categories,
    currentCategory,
    layoutOverrides,

    saveModalHash,
    saveModalExpiresInDays,
    saveModalError,
    saveModalLoading,
    handleSaveToDb,
    saveGraph,

    // file ops
    jsonHasLayout,
    loadJsonGraph,
    uploadFileWithNamespace,
    recomputeCurrentLayout,
    changeCurrentCategory,

    // export/analyze
    handleExport,
    handleExportHtml,
    handleAnalyze,
  };
}
