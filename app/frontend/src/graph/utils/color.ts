import type { RGBA } from "../types";

/**
 * Converts a CSS hex colour to the 0..1-per-channel form Cosmos expects.
 * Accepts both #abc and #aabbcc, with or without the leading #. Anything else
 * falls back to opaque white, so a bad colour shows up on screen instead of
 * throwing mid-render.
 */
export const hexToRgba01 = (hex: string, alpha = 0.9): RGBA => {
  let h = hex.trim();
  if (h.startsWith("#")) h = h.slice(1);

  if (h.length === 3) {
    const r = parseInt(h[0] + h[0], 16);
    const g = parseInt(h[1] + h[1], 16);
    const b = parseInt(h[2] + h[2], 16);
    return [r / 255, g / 255, b / 255, alpha];
  }

  if (h.length === 6) {
    const r = parseInt(h.slice(0, 2), 16);
    const g = parseInt(h.slice(2, 4), 16);
    const b = parseInt(h.slice(4, 6), 16);
    return [r / 255, g / 255, b / 255, alpha];
  }

  return [1, 1, 1, alpha];
};

/** Neutral grey for edges with no highlight role. */
export const COLOR_DEFAULT_LINK: RGBA = [0.7, 0.7, 0.7, 1.0];
