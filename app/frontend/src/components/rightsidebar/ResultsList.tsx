import React from "react";
import type { GraphNode } from "../../graph/types";
import ResultCard from "./ResultCard";
import EmptyState from "./EmptyState";

interface ResultsListProps {
  type: "search" | "favorites";
  items: GraphNode[];
  onSelectNode: (node: GraphNode) => void;
  onHoverResultCard?: (node?: GraphNode) => void;
}

const ResultsList: React.FC<ResultsListProps> = ({
  type,
  items,
  onSelectNode,
  onHoverResultCard,
}) => {
  if (items.length === 0) {
    return <EmptyState type={type} />;
  }

  return (
    <ul className="space-y-2">
      {items.map((node) => (
        <ResultCard
          key={`${type}-${node.index ?? 0}`}
          node={node}
          onSelect={onSelectNode}
          onHoverResultCard={onHoverResultCard}
        />
      ))}
    </ul>
  );
};

export default ResultsList;
