import React from "react";
import { errMessage } from "../utils/errors";
import { clearHashInUrl } from "../graph/url";
import { getGraphsInGroup, deleteGraphFromGroup, type GraphListItem } from "../graph/api/groups";
import { loadGraphByHash, type LoadedGraph } from "../graph/api/graphs";
import type { GraphDataApi } from "./useGraphData";

/**
 * The "load from database" dialog: unlocking a group, listing its graphs,
 * opening one and deleting one.
 *
 * It needs a way to apply a graph, so it takes applyLoadedGraph rather than
 * owning the loading machinery. Four named dependencies is the honest cost of
 * this seam; the alternative was leaving it inside useGraphLoader. Its loading
 * and error state is its own and separate from the global loading flags, which
 * is what let it come out at all.
 */
export function useGraphDbPicker(params: {
  graphData: GraphDataApi;
  applyLoadedGraph: (
    data: LoadedGraph,
    options?: { urlHash?: string | null; fit?: boolean }
  ) => void;
  fitView: () => void;
  markSyncInitialized: (v: boolean) => void;
}) {
  const { applyLoadedGraph, fitView, markSyncInitialized } = params;
  const { currentGraphHash, setCurrentGraphHash } = params.graphData;

  const [graphList, setGraphList] = React.useState<GraphListItem[]>([]);
  const [graphListOpen, setGraphListOpen] = React.useState(false);

  /** Kept in a ref so deleting a graph later still knows the group's password. */
  const activeGroup = React.useRef<{ name: string; password: string } | null>(null);

  const [loadFromDbError, setLoadFromDbError] = React.useState<string | null>(null);
  const [loadFromDbLoading, setLoadFromDbLoading] = React.useState(false);

  /** Unlocks a group and opens the picker, unless the group turns out empty. */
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
    [graphList, currentGraphHash, setCurrentGraphHash, markSyncInitialized]
  );

  return {
    graphList,
    graphListOpen,
    setGraphListOpen,
    loadFromDbError,
    loadFromDbLoading,
    handleLoadFromDbSubmit,
    handleSelectGraphFromDb,
    handleDeleteGraphFromDb,
  };
}
