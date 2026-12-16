import { createContext, useContext } from "react";
import type { GraphNode } from "../../graph/types";

export type NodeListActions = {
  /** Selects a node picked from one of the lists. */
  onSelectNode: (node: GraphNode) => void;
  /** Highlights the node under the cursor; called with nothing on leave. */
  onHoverResultCard?: (node?: GraphNode) => void;
  /** Node labels by index, for lists that only hold an index. */
  nodeNames?: string[] | null;
};

export const NodeListContext = createContext<NodeListActions | null>(null);

/**
 * The callbacks and labels shared by the search, favorites and comments panels
 * and by the cards inside them.
 *
 * They used to be drilled four levels through all three panels. The value the
 * provider passes has to stay memoized: ResultCard is wrapped in React.memo,
 * and a context change re-renders a consumer whatever the memo says.
 */
export function useNodeList(): NodeListActions {
  const value = useContext(NodeListContext);

  if (!value) {
    throw new Error("useNodeList must be called inside a NodeListProvider");
  }

  return value;
}
