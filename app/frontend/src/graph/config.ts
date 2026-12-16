import type { GraphColors } from "./types";

/** Canvas background per theme. The light value also drives HTML export. */
export const DEFAULT_BACKGROUND_BY_THEME = {
  light: "#ffffff",
  dark: "#000000",
} as const;

/**
 * Starting palette for a freshly loaded graph.
 *
 * Note that `background` is resolved once, when this module is first imported,
 * by reading the `dark` class that index.html sets before React mounts. It does
 * not track later theme switches; SettingsModal writes the new background into
 * graph config when the user toggles the theme.
 */
export const DEFAULT_GRAPH_COLORS: GraphColors = {
  default: "#6B7280",   // gray-500
  parent: "#EF4444",    // red-500
  child: "#22C55E",     // green-500
  selected: "#3B82F6",  // blue-500
  hover: "#F97316",   // orange-500
  search: "#FACC15",        // yellow-400
  background: typeof document !== "undefined" &&
  document.documentElement.classList.contains("dark")
  ? DEFAULT_BACKGROUND_BY_THEME.dark
  : DEFAULT_BACKGROUND_BY_THEME.light

};

/** Point radius before any per-node scaling for search or focus hits. */
export const DEFAULT_POINT_SIZE = 1;
/** Opacity multiplier applied to nodes outside the focus set. */
export const DEFAULT_MASKED_POINT_OPACITY = 0.2;
/** Opacity multiplier applied to edges outside the focus set. */
export const DEFAULT_MASKED_LINK_OPACITY = 0.2;
