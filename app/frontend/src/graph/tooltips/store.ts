import type { NodeTooltip } from "./positions";

export type TooltipSnapshot = {
  /** Tooltips pinned to selected nodes. */
  pinned: NodeTooltip[];
  /** The tooltip following the cursor, if a node is hovered. */
  hover: NodeTooltip | null;
};

export type TooltipStore = {
  subscribe: (listener: () => void) => () => void;
  getSnapshot: () => TooltipSnapshot;
  setPinned: (pinned: NodeTooltip[]) => void;
  setHover: (hover: NodeTooltip | null) => void;
};

const EMPTY_SNAPSHOT: TooltipSnapshot = { pinned: [], hover: null };

/**
 * Keeps tooltip positions outside React state.
 *
 * They are recomputed on every zoom frame and on pointer movement, so holding
 * them in useState re-rendered whichever component called useGraph, and with it
 * that component's whole subtree. Behind a store only the subscribed layer
 * re-renders.
 */
export function createTooltipStore(): TooltipStore {
  let snapshot: TooltipSnapshot = EMPTY_SNAPSHOT;
  const listeners = new Set<() => void>();

  const emit = () => {
    for (const listener of listeners) listener();
  };

  return {
    subscribe: (listener) => {
      listeners.add(listener);
      return () => {
        listeners.delete(listener);
      };
    },

    // Returns the same object until something actually changes.
    // useSyncExternalStore re-renders in a loop otherwise.
    getSnapshot: () => snapshot,

    setPinned: (pinned) => {
      if (pinned === snapshot.pinned) return;
      // Clearing an already empty list would render identically.
      if (pinned.length === 0 && snapshot.pinned.length === 0) return;
      snapshot = { pinned, hover: snapshot.hover };
      emit();
    },

    setHover: (hover) => {
      if (hover === snapshot.hover) return;
      snapshot = { pinned: snapshot.pinned, hover };
      emit();
    },
  };
}
