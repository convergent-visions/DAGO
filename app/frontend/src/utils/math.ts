/**
 * Constrains a number to an inclusive range.
 *
 * When `min` is greater than `max` the range is degenerate and `min` wins. The
 * analysis panel relies on that: it can compute an inverted vertical range on a
 * very short viewport, and pinning the panel to the lower bound keeps its
 * header reachable.
 */
export const clamp = (value: number, min: number, max: number) =>
  Math.max(min, Math.min(max, value));

/** Constrains a number to 0..1, the range the renderer expects for opacities. */
export const clamp01 = (value: number) => clamp(value, 0, 1);
