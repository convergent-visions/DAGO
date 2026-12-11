import React from "react";
import TabNavigation from "./TabNavigation";
import { NodeInfoProps } from "../leftsidebar/NodeInfo";
import { useFavorites } from "../../hooks/useFavorites";
import { SearchPanel } from "./SearchPanel";
import { FavoritesPanel } from "./FavoritesPanel";
import CommentsPanel from "./CommentsPanel";
import { useResizableSidebar } from "../../hooks/useResizableSidebar";

type TabKey = "search" | "favorites" | "comments";

interface RightSidebarProps {
  results: NodeInfoProps[];
  onSearch: (field: string, query: string) => void;
  onSelectNode: (node: NodeInfoProps) => void;
  expanded: boolean;
  onExpandedChange: (expanded: boolean) => void;
  activeTab: TabKey;
  onTabChange: (tab: TabKey) => void;
  error?: string | null;
  onOptionsChange?: (opts: { matchCase: boolean; matchWords: boolean }) => void;
  filters?: { id: string; field: string; query: string }[];
  onRemoveFilter?: (id: string) => void;
  onHoverResultCard?: (node?: NodeInfoProps) => void;
  nodeNames?: string[] | null;
}

const COLLAPSED_W = 64;
const MIN_W = 260;
const DEFAULT_W = 320;
const MAX_W = 360;

const RS_KEY = "rightSidebarWidth";

const RightSidebar: React.FC<RightSidebarProps> = ({
  results,
  onSearch,
  onSelectNode,
  expanded,
  onExpandedChange,
  activeTab,
  onTabChange,
  error,
  onOptionsChange,
  filters,
  onRemoveFilter,
  onHoverResultCard,
  nodeNames,
}) => {
  const { favorites: favoriteIndices = [] } = useFavorites();

  const { width, isResizing, startResize } = useResizableSidebar({
    expanded,
    side: "right",
    collapsedWidth: COLLAPSED_W,
    minWidth: MIN_W,
    maxWidth: MAX_W,
    defaultWidth: DEFAULT_W,
    storageKey: RS_KEY,
  });

  const handleTabClick = React.useCallback(
    (tab: TabKey) => {
      onHoverResultCard?.();
      if (tab === activeTab) {
        onExpandedChange(!expanded);
      } else {
        onTabChange(tab);
        if (!expanded) onExpandedChange(true);
      }
    },
    [activeTab, expanded, onExpandedChange, onTabChange, onHoverResultCard]
  );

  const tabPanelId = `right-panel-${activeTab}`;
  const labelledBy =
    activeTab === "search"
      ? "tab-search"
      : activeTab === "favorites"
      ? "tab-favorites"
      : "tab-comments";

  return (
    <div
      className={[
        "fixed top-0 right-0 z-40 h-screen flex",
        "overflow-visible backdrop-blur-xl shadow-2xl",
        "bg-white/85 text-gray-900 shadow-black/10",
        "dark:bg-black/90 dark:text-gray-200 dark:shadow-black/40",
        isResizing ? "transition-none" : "transition-[width] duration-200",
        "overflow-hidden",
      ].join(" ")}
      onMouseLeave={() => onHoverResultCard?.()}
      style={{ width }}
      aria-expanded={expanded}
    >
      {/* RESIZE HANDLE (left edge) */}
      {expanded && (
        <div
          className="absolute top-0 left-0 h-full w-3 cursor-col-resize"
          onMouseDown={(e) => startResize(e.clientX)}
          role="separator"
          aria-orientation="vertical"
          aria-label="Resize sidebar"
        >
          <div className="absolute top-0 left-0 h-full w-1.5 hover:w-2 transition-[width] hover:bg-blue-500/20" />
        </div>
      )}

      <TabNavigation
        activeTab={activeTab}
        expanded={expanded}
        onTabClick={handleTabClick}
      />

      <div
        id={tabPanelId}
        role="tabpanel"
        aria-labelledby={labelledBy}
        className={`flex-1 h-full min-w-0 transition-opacity duration-150 ${
          expanded ? "opacity-100" : "opacity-0 pointer-events-none"
        } overflow-x-visible`}
        aria-hidden={!expanded}
      >
        {activeTab === "search" && (
          <SearchPanel
            results={results}
            onSearch={onSearch}
            onSelectNode={onSelectNode}
            error={error}
            onOptionsChange={onOptionsChange}
            filters={filters ?? []}
            onRemoveFilter={onRemoveFilter}
            onHoverResultCard={onHoverResultCard}
          />
        )}

        {activeTab === "favorites" && (
          <FavoritesPanel
            favorites={favoriteIndices}
            onSelectNode={onSelectNode}
            onHoverResultCard={onHoverResultCard}
            nodeNames={nodeNames}
          />
        )}

        {activeTab === "comments" && (
          <CommentsPanel
            onSelectNode={onSelectNode}
            onHoverResultCard={onHoverResultCard}
            nodeNames={nodeNames}
          />
        )}
      </div>
    </div>
  );
};

export default RightSidebar;
