import { API_BASE, fetchJson } from "./base";

/**
 * One node's attributes. Only `name` is known up front; the rest varies with
 * the source format, which is why NodeInfo renders whatever keys it is handed.
 */
export type NodeApiResponse = {
  name?: string;
  [key: string]: unknown;
};

/** Fetches one node's attributes by its index in the current graph. */
export function fetchNodeData(uuid: string, index: number) {
  return fetchJson<NodeApiResponse>(
    `${API_BASE}/node/${uuid}/${index}`
  );
}
