import React from "react";
import type { CommentItem } from "./useComments";
import { errMessage } from "../utils/errors";
import { setGraphHashInUrl } from "../graph/url";
import { saveGraphToDb, type SaveGraphBody } from "../graph/api/graphs";
import type { GraphDataApi } from "./useGraphData";

/**
 * Saving the current graph to the database, and the state its modal shows.
 *
 * Separate from useGraphLoader because this writes rather than reads: it never
 * touches applyLoadedGraph or the loading flags. Its only link to the loaded
 * graph is through useGraphData, which owns the hash it updates on success.
 */
export function useGraphSave(params: {
  graphData: GraphDataApi;
  currentGraphUUID: string | null;
  favorites: number[];
  comments: CommentItem[];
}) {
  const { currentGraphUUID, favorites, comments } = params;
  const { graphConfig, currentGraphHash, setCurrentGraphHash } = params.graphData;

  const [saveModalHash, setSaveModalHash] = React.useState<string | null>(null);
  const [saveModalExpiresInDays, setSaveModalExpiresInDays] = React.useState<
    number | null
  >(null);
  const [saveModalError, setSaveModalError] = React.useState<string | null>(null);
  const [saveModalLoading, setSaveModalLoading] = React.useState(false);

  /**
   * Builds the request body, optionally scoped to a group.
   *
   * Positions and links are sent empty on purpose: the backend already holds
   * the geometry for this session and only the annotations are being saved.
   */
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

  /**
   * Sends the body and adopts the hash the backend returns, both as the current
   * graph and in the address bar, so the saved graph is immediately shareable.
   */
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
    [currentGraphUUID, setCurrentGraphHash]
  );

  return {
    saveModalHash,
    saveModalExpiresInDays,
    saveModalError,
    saveModalLoading,
    handleSaveToDb,
    saveGraph,
  };
}
