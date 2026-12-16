import { useCallback, useEffect, useRef } from "react";
import {
  computeShortestPathToRoot,
  type ParentsByNode,
} from "../graph/utils/relationships";

/** Resolved focus values, named as `applyGraphColors` expects them. */
export type FocusSnapshot = {
  focusMode: "off" | "on";
  focusedNodeIndices: Set<number>;
  focusPathNodeIndices: Set<number>;
  focusPathEdgeIndices: Set<number>;
};

/**
 * Owns focus mode: which nodes are focused, and the path from each of them to
 * a root when the caller asks for it.
 *
 * The four refs behind this are private to this hook. They used to sit in
 * useGraph, where the colouring step, the tooltip recompute and the Cosmos
 * event handlers all reached into them directly.
 *
 * Why refs: focus is read inside Cosmos click and hover handlers, which fire
 * outside React's render cycle and need the current value synchronously.
 *
 * The first two effects mirror the caller's props, and are the same symptom
 * described in useRenderConfig: the caller owns this state because it renders
 * from it too. The third is not a mirror - it derives the path and genuinely
 * belongs here.
 */
export function useFocusMode(params: {
  focusMode?: "off" | "on";
  focusedNodeIndices?: Set<number>;
  highlightPathToRoot?: boolean;
  parentsByNode: ParentsByNode;
}) {
  const { focusMode, focusedNodeIndices, highlightPathToRoot, parentsByNode } = params;

  const focusModeRef = useRef<"off" | "on">(focusMode ?? "off");
  const focusedNodeIndicesRef = useRef<Set<number>>(focusedNodeIndices ?? new Set());

  const focusPathNodeIndicesRef = useRef<Set<number>>(new Set());
  const focusPathEdgeIndicesRef = useRef<Set<number>>(new Set());

  useEffect(() => {
    focusModeRef.current = focusMode ?? "off";
  }, [focusMode]);

  useEffect(() => {
    focusedNodeIndicesRef.current = focusedNodeIndices ?? new Set();
  }, [focusedNodeIndices]);

  /**
   * Derives the union of the shortest paths from every focused node to a root.
   *
   * Cleared when focus is off, when the caller has not asked for the path, or
   * when nothing is focused, so the colouring step never draws a stale path.
   */
  useEffect(() => {
    const pathNodes = new Set<number>();
    const pathEdges = new Set<number>();

    if (focusMode !== "on" || !highlightPathToRoot || !focusedNodeIndices) {
      focusPathNodeIndicesRef.current = pathNodes;
      focusPathEdgeIndicesRef.current = pathEdges;
      return;
    }

    for (const focusedNodeIndex of focusedNodeIndices) {
      const { pathNodes: nodePath, pathEdges: edgePath } = computeShortestPathToRoot(
        focusedNodeIndex,
        parentsByNode
      );

      for (const nodeIndex of nodePath) {
        pathNodes.add(nodeIndex);
      }

      for (const edgeIndex of edgePath) {
        pathEdges.add(edgeIndex);
      }
    }

    focusPathNodeIndicesRef.current = pathNodes;
    focusPathEdgeIndicesRef.current = pathEdges;
  }, [focusMode, highlightPathToRoot, focusedNodeIndices, parentsByNode]);

  /** The current values, read at call time. Stable: it closes over refs only. */
  const getFocusState = useCallback(
    (): FocusSnapshot => ({
      focusMode: focusModeRef.current,
      focusedNodeIndices: focusedNodeIndicesRef.current,
      focusPathNodeIndices: focusPathNodeIndicesRef.current,
      focusPathEdgeIndices: focusPathEdgeIndicesRef.current,
    }),
    []
  );

  /**
   * Drops the derived path without touching focus itself, for the reset that
   * runs when a new graph loads. The path effect recomputes it if it still
   * applies.
   */
  const clearFocusPath = useCallback(() => {
    focusPathNodeIndicesRef.current = new Set();
    focusPathEdgeIndicesRef.current = new Set();
  }, []);

  return { getFocusState, clearFocusPath };
}
