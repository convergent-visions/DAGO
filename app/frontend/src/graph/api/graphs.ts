import { API_BASE, fetchJson } from "./base";
import type { CommentItem } from "../../hooks/useComments";
import type { AnalysisResult, ExportGraphPayload } from "../types";

/**
 * Layout the backend should compute. Hierarchical is the default; radial is
 * also the automatic fallback when the hierarchical solver gives up, which the
 * responses report back as `fallback_used`.
 */
export type LayoutType = "hierarchical" | "radial";

/** Optional tuning knobs for the hierarchical solver, in backend snake_case. */
export type LayoutOverrides = {
  box_width_coeff?: number;
  min_required_distance_between_adjacent_levels?: number;
  nested_colour_child_padding?: number;
};

/**
 * A graph ready to render. `canvas_positions` is a flat x,y list and `links` a
 * flat source,target list, both converted to Float32Array by the caller.
 * `graph_hash` is present only for graphs that live in the database, and the
 * annotation sync stays off without it. `categories` is populated for .obo
 * ontologies only.
 */
export type LoadedGraph = {
  layout_overrides?: LayoutOverrides;
  graph_hash?: string;
  uuid: string;
  canvas_positions: number[];
  links: number[];
  names?: string[];
  meta?: Record<string, unknown>;
  config?: {
    point_size?: number;
    favorites?: number[];
    comments?: CommentItem[];
  };
  fallback_used?: boolean;
  categories?: string[] | null;
  current_category?: string | null;
};

/**
 * Result of switching ontology category. Deliberately not a LoadedGraph: the
 * new category renumbers the nodes, so favorites and comments from the old one
 * no longer refer to anything and the caller drops them.
 */
export type ChangeCategoryResult = {
  layout_overrides?: LayoutOverrides;
  uuid: string;
  canvas_positions: number[];
  links: number[];
  names?: string[];
  space_size?: number;
  fallback_used?: boolean;
  category: string;
};

/** One progress line from the streaming upload endpoint. */
export type GraphProgressEvent = {
  stage: string;
  message: string;
};

/** Loads a saved graph by its hash, the same value used in the ?g= link. */
export async function loadGraphByHash(hash: string) {
  return fetchJson<LoadedGraph>(`${API_BASE}/load_graph/${hash}`);
}

/** Fetches the full graph for JSON or standalone-HTML export. */
export async function exportGraph(uuid: string) {
  return fetchJson<ExportGraphPayload>(`${API_BASE}/export_graph/${uuid}`);
}

/** Runs backend graph analysis. Accepts null only to fail fast with a message. */
export async function analyzeGraph(uuid: string | null) {
  if (!uuid) throw new Error("No graph uuid");
  return fetchJson<AnalysisResult>(`${API_BASE}/analyze_graph/${uuid}`, { method: "POST" });
}

/**
 * Uploads a .json graph. `layoutType` is ignored by the backend when the file
 * already carries node positions.
 */
export async function loadGraphFromJson(file: File, layoutType: LayoutType) {
  const formData = new FormData();
  formData.append("file", file);
  formData.append("layout_type", layoutType);

  return fetchJson<LoadedGraph>(`${API_BASE}/load_graph_from_json`, {
    method: "POST",
    body: formData,
  });
}

/**
 * Uploads a .obo or .txt file and builds the graph, reporting progress as it
 * goes. Used instead of loadGraphFromJson because parsing and layout of a large
 * ontology takes long enough to need a progress bar.
 *
 * The endpoint answers with newline-delimited JSON rather than one document:
 * each line is a GraphProgressEvent, the `done` line carries the graph itself,
 * and an `error` line aborts the read and throws. Partial lines are buffered
 * across reads, so a stage message split across two chunks still parses.
 * Throws if the stream ends without a `done` line.
 *
 * Note that the per-line handling exists twice, once in the read loop and once
 * for whatever is left in the buffer after it; the two copies must stay in step.
 */
export async function makeGraphStructure(
  file: File,
  rootNamespace: string,
  layoutType: LayoutType,
  onProgress?: (event: GraphProgressEvent) => void
): Promise<LoadedGraph> {
  const formData = new FormData();
  formData.append("file", file);
  formData.append("root", rootNamespace);
  formData.append("layout_type", layoutType);

  const response = await fetch(
    `${API_BASE}/flask_make_graph_structure`,
    {
      method: "POST",
      body: formData,
    }
  );

  if (!response.ok) {
    const errorBody = (await response.json().catch(() => null)) as
      | { error?: string }
      | null;

    throw new Error(
      errorBody?.error ?? `Request failed with status ${response.status}`
    );
  }

  if (!response.body) {
    throw new Error("Response body is empty");
  }

  const reader = response.body.getReader();
  const decoder = new TextDecoder();

  let buffer = "";
  let result: LoadedGraph | null = null;

  while (true) {
    const { value, done } = await reader.read();

    if (value) {
      buffer += decoder.decode(value, { stream: true });
    }

    const lines = buffer.split("\n");
    buffer = lines.pop() ?? "";

    for (const line of lines) {
      if (!line.trim()) {
        continue;
      }

      const event = JSON.parse(line) as GraphProgressEvent & {
        data?: LoadedGraph;
      };

      onProgress?.({ stage: event.stage, message: event.message });

      if (event.stage === "error") {
        await reader.cancel().catch(() => {});
        throw new Error(event.message);
      }

      if (event.stage === "done" && event.data) {
        result = event.data;
      }
    }

    if (done) {
      break;
    }
  }

  buffer += decoder.decode();

  if (buffer.trim()) {
    const event = JSON.parse(buffer) as GraphProgressEvent & {
      data?: LoadedGraph;
    };

    onProgress?.({ stage: event.stage, message: event.message });

    if (event.stage === "error") {
      await reader.cancel().catch(() => {});
      throw new Error(event.message);
    }

    if (event.stage === "done" && event.data) {
      result = event.data;
    }
  }

  if (!result) {
    throw new Error("Graph loading finished without result");
  }

  return result;
}

/** Recomputes positions for the loaded graph, keeping its nodes and identity. */
export async function recomputeLayout(graphUuid: string, layoutType: LayoutType, layoutOverrides?: LayoutOverrides) {
  return fetchJson<LoadedGraph>(`${API_BASE}/recompute_layout/${graphUuid}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ layout_type: layoutType, layout_overrides: layoutOverrides }),
  });
}

/** Switches which ontology category is rendered, renumbering the nodes. */
export async function changeCategory(
  graphUuid: string,
  category: string,
  layoutType: LayoutType,
  layoutOverrides?: LayoutOverrides
) {
  return fetchJson<ChangeCategoryResult>(`${API_BASE}/change_category/${graphUuid}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ category, layout_type: layoutType, layout_overrides: layoutOverrides }),
  });
}

/**
 * Save payload. Omit `group_name` and `group_password` to save without a group,
 * which makes the graph temporary - see `expires_in_days` on the result.
 */
export type SaveGraphBody = {
  canvas_positions: number[];
  links: number[];
  graph_hash: string | null;

  point_size: number | null;
  favorites: number[];
  comments: CommentItem[];

  group_name?: string;
  group_password?: string;
};

/**
 * Fields the config endpoint accepts from this app. The backend also allows
 * incremental variants (favorite_add, comment_remove, vertices, name), which no
 * caller uses: the sync hook always replaces both lists at once.
 */
export type GraphConfigUpdate = {
  favorites: number[];
  comments: CommentItem[];
};

export type SaveGraphResult = {
  hash: string;
  // Set only for graphs saved without a group, those are removed after a while.
  expires_in_days: number | null;
};

/** Saves the graph and returns the hash to share it by. */
export async function saveGraphToDb(uuid: string | null, body: SaveGraphBody) {
  if (!uuid) throw new Error("No graph uuid");
  return fetchJson<SaveGraphResult>(`${API_BASE}/save_graph/${uuid}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  });
}

/**
 * Overwrites the stored favorites and comments for a saved graph. The sync hook
 * serialises these writes itself rather than aborting in-flight ones, so
 * `signal` is currently unused by every caller.
 */
export async function updateGraphConfig(
  hash: string,
  payload: GraphConfigUpdate,
  signal?: AbortSignal
) {
  return fetchJson<{ status: string }>(`${API_BASE}/update_graph_config/${hash}`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(payload),
    signal,
  });
}
