import type { AnalysisResult } from "../../graph/types";

export type NodeRef = { index: number };

export interface AnalysisPanelProps {
  result: AnalysisResult;
  onClose: () => void;
  nodeNames?: string[] | null;
  onSelectNode?: (node: NodeRef) => void;
  onHoverResultCard?: (node?: NodeRef) => void;
}
