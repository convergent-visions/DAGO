import React from "react";
import { getGroups, type GroupInfo } from "../graph/api/groups";
import { errMessage } from "../utils/errors";

/**
 * Loads the list of saved-graph groups, with its own loading and error state.
 *
 * Independent of the rest of the loading machinery: both the load and the save
 * dialog show this list, and neither needs a graph to be open.
 */
export function useGraphGroups() {
  const [groups, setGroups] = React.useState<GroupInfo[]>([]);
  const [groupsLoading, setGroupsLoading] = React.useState(false);
  const [groupsError, setGroupsError] = React.useState<string | null>(null);

  const fetchGroups = React.useCallback(async () => {
    try {
      setGroupsLoading(true);
      setGroupsError(null);
      const data = await getGroups();
      setGroups(data);
    } catch (e) {
      setGroupsError(errMessage(e, "Unexpected error while loading groups."));
      throw e;
    } finally {
      setGroupsLoading(false);
    }
  }, []);

  return { groups, groupsLoading, groupsError, fetchGroups };
}
