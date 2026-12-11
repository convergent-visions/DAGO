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