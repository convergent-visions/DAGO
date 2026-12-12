import type { GroupInfo } from "../../../graph/api/groups";

export interface LoadSourceModalProps {
  open: boolean;
  onClose: () => void;

  onSelectFile: () => void;
  onSelectHash: (hash: string) => void | Promise<void>;
  onSelectDb: (groupName: string, password: string) => void | Promise<void>;

  loading: boolean;
  error: string | null;
  groups: GroupInfo[];
  onRefreshGroups: () => void;
}
