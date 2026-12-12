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