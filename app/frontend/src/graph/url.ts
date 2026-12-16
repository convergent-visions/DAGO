/**
 * The shareable-link format, in one place: a graph's hash travels in the `g`
 * query parameter.
 *
 * These are plain functions rather than hooks. They read and write
 * `window.location` and `window.history` and touch no React state, so wrapping
 * them in `useCallback` only added them to dependency lists for nothing.
 */

const GRAPH_HASH_PARAM = "g";

/**
 * The graph hash a visitor arrived with, or null.
 *
 * Accepts the older `#hash` form as well as `?g=`, because links shared before
 * the query parameter existed still have to open.
 */
export function readGraphHashFromUrl(): string | null {
  const byQuery = new URLSearchParams(window.location.search).get(GRAPH_HASH_PARAM);
  const byHash = window.location.hash ? window.location.hash.slice(1) : null;

  return byQuery || byHash || null;
}

/**
 * Points the address bar at a graph without navigating, so a reload or a copied
 * link reopens the same graph.
 */
export function setGraphHashInUrl(hash: string): void {
  const url = new URL(window.location.href);
  url.searchParams.set(GRAPH_HASH_PARAM, hash);
  window.history.replaceState(null, "", url.toString());
}

/** Drops the graph from the address bar, in both the query and legacy forms. */
export function clearHashInUrl(): void {
  const url = new URL(window.location.href);
  url.searchParams.delete(GRAPH_HASH_PARAM);
  url.hash = "";
  window.history.replaceState(null, "", url.toString());
}
