export type Pos = { x: number; y: number };

/**
 * Formats a percentage to one decimal place, or "-" when there is no value.
 *
 * The dash is the panel's shared marker for a statistic the backend did not
 * return, so an absent number never renders as "NaN%" or "0%".
 */
export function fmtPct(x?: number) {
  if (x === undefined || Number.isNaN(x)) return "-";
  return `${x.toFixed(1)}%`;
}

/**
 * Formats a number for display, keeping integers whole and rounding the rest.
 *
 * Degree counts are integers and should not read as "12.00"; averages and
 * ratios need the decimals. Returns "-" when there is no value.
 */
export function fmtNum(x?: number, digits = 2) {
  if (x === undefined || Number.isNaN(x)) return "-";
  return Number.isInteger(x) ? String(x) : x.toFixed(digits);
}

/** Fallback label for a vertex the loaded graph supplies no name for. */
export function defaultVertexLabel(vertexId: number) {
  return `v${vertexId}`;
}
