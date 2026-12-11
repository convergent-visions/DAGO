import { API_BASE, fetchJson } from "./base";
import type { NodeInfoProps } from "../../components/leftsidebar/NodeInfo";

/**
 * One active search term. `id` is client-side only, used as a React key and to
 * remove the chip; the backend only ever sees `field` and `query`.
 */
export type SearchFilter = {
  id: string;
  field: string;
  query: string;
};

/** Case and whole-word toggles, applied by the backend to every filter. */
export type SearchOptions = {
  matchCase: boolean;
  matchWords: boolean;
};

/**
 * Runs all active filters as a single query. The backend may answer with one
 * node instead of an array, so callers normalise the result before use.
 */
export async function searchNodes(
  graphUUID: string | null,
  filters: Array<Pick<SearchFilter, "field" | "query">>,
  options: SearchOptions
) {
  if (!graphUUID) throw new Error("No graph uuid");

  return fetchJson<NodeInfoProps[] | NodeInfoProps>(`${API_BASE}/search_node/${graphUUID}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({
      filters,
      matchCase: options.matchCase,
      matchWords: options.matchWords,
    }),
  });
}
