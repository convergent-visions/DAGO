import { API_BASE, fetchJson } from "./base";

/** A named, password-protected bucket that saved graphs can belong to. */
export type GroupInfo = {
  group_name: string;
  created_at?: string;
};

/** One row in the saved-graph picker. `id` doubles as the graph's hash. */
export type GraphListItem = {
  id: string;
  name?: string;
  num_of_vertices?: number;
  last_entry_update?: string;
};

/** Lists group names. Needs no password, unlike reading a group's contents. */
export function getGroups() {
  return fetchJson<GroupInfo[]>(`${API_BASE}/groups`);
}

/**
 * Deletes one saved graph. Takes the group credentials because deletion is
 * authorised per group, not per graph.
 */
export function deleteGraphFromGroup(
  graphId: string,
  groupName: string,
  password: string
) {
  return fetchJson<{ deleted: string }>(
    `${API_BASE}/graph/${encodeURIComponent(graphId)}`,
    {
      method: "DELETE",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ group_name: groupName, group_password: password }),
    }
  );
}

/**
 * Lists the graphs in a group. POST rather than GET because the password goes
 * in the body instead of the URL.
 */
export function getGraphsInGroup(groupName: string, password: string) {
  return fetchJson<GraphListItem[]>(
    `${API_BASE}/groups/${encodeURIComponent(groupName)}/graphs`,
    {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ password }),
    }
  );
}
