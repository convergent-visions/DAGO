/**
 * The six node/edge roles the renderer can paint, plus the canvas background.
 * Values are CSS hex strings; `hexToRgba01` converts them for WebGL.
 */
export type GraphColors = {
  default: string;
  parent: string;
  child: string;
  selected: string;
  hover: string;
  search: string;
  background: string;
};

/** A colour in the 0..1-per-channel form Cosmos expects, not 0..255. */
export type RGBA = [number, number, number, number];

/**
 * How the graph is drawn: point size, palette and how far masked points and
 * links fade when focus mode dims everything off the chosen path.
 *
 * Both MainApp and useGraphLoader held their own identical copy of this type.
 */
export type GraphConfig = {
  pointSize: number;
  colors: GraphColors;
  maskedPointOpacity: number;
  maskedLinkOpacity: number;
};

/** Min/avg/median/max for one degree direction, as the analysis endpoint reports it. */
export type DegreeStats = { min: number; avg: number; median?: number; max: number };

/**
 * What /analyze_graph returns. Almost everything is optional because the
 * backend grew the payload over time and older saved graphs predate the newer
 * metrics; the panel renders whichever fields are present.
 */
export interface AnalysisResult {
  basic?: {
    n_vertices: number;
    n_edges: number;

    roots?: { count: number; pct: number };
    sinks?: { count: number; pct: number };

    n_roots?: number;
    n_sinks?: number;

    isolated_vertices?: number;
    n_isolated?: number;

    multi_parent?: { count: number; pct: number };
    multi_parent_vertices?: number;
    multi_parent_pct?: number;

    multi_child?: { count: number; pct: number };
    chain_vertices?: { count: number; pct: number };

    in_degree?: DegreeStats;
    out_degree?: DegreeStats;

    avg_nonzero_in_degree?: number;
    avg_nonzero_out_degree?: number;

    density?: number;
    max_possible_edges?: number;

    top_in_degree_vertices?: Array<{ vertex: number; in_degree: number }>;
    top_out_degree_vertices?: Array<{ vertex: number; out_degree: number }>;
  };
  hierarchy_levels?: Record<string, number>;
}

/** One vertex in an /export_graph payload: position, neighbours, and its own properties. */
export type ExportGraphVertex = {
  index: number;
  N: number[];
  pos: [number, number];
  name?: string;
  [key: string]: unknown;
};

export type ExportGraphPayload = {
  name: string;
  num_of_vertices: number;
  vertices: ExportGraphVertex[];
  point_size?: number;
};

/**
 * A node as the app passes it around: the fields every consumer relies on plus
 * whatever vertex properties the source graph carried.
 *
 * Those properties sit flat on the object rather than under a nested key
 * because NodeInfo renders whatever it finds, so the set is open by design.
 * They are typed `unknown`, not `any`, so a consumer has to narrow before use.
 *
 * `name` is declared required because every consumer renders it, but the search
 * endpoint only returns it when the graph actually has a `name` vertex
 * property. Nodes built in the app fill it in; raw search hits may not.
 */
export type GraphNode = {
  /** Display label. */
  name: string;
  /** Position in the renderer's point arrays. Absent on synthetic entries. */
  index?: number;
  [vertexProperty: string]: unknown;
};