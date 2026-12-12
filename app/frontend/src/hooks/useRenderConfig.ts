import { useCallback, useEffect, useRef } from "react";
import { DEFAULT_GRAPH_COLORS } from "../graph/config";
import type { GraphColors } from "../graph/types";

/** What a caller may set; every field falls back to a default. */
export type RenderConfigInput = {
  pointSize?: number;
  colors?: GraphColors;
  maskedPointOpacity?: number;
  maskedLinkOpacity?: number;
};

/** Resolved values, named as `applyGraphColors` expects them. */
export type RenderConfigSnapshot = {
  colors: GraphColors;
  size: number;
  maskedPointOpacity: number;
  maskedLinkOpacity: number;
};

const DEFAULT_POINT_SIZE = 1;
const DEFAULT_MASKED_OPACITY = 0.2;

/**
 * Owns how the graph is drawn: palette, point size and how far masked points
 * and links fade.
 *
 * The values are held in refs, not state, because the colouring step runs from
 * Cosmos callbacks and animation frames and has to read them synchronously.
 * They live here rather than in useGraph so that only this hook can read them:
 * the colouring step used to reach into four refs that anything in a 912-line
 * scope could touch.
 *
 * The four effects below mirror the caller's props into those refs. They are a
 * symptom, not a design: the caller owns this state as React state because it
 * also renders from it. Giving this hook the state outright would remove them,
 * and with them the one-commit lag a ref written in an effect carries. That is
 * a behaviour change, so it is deliberately not part of this step.
 */
export function useRenderConfig(initialConfig?: RenderConfigInput) {
  const colorsRef = useRef<GraphColors>(
    initialConfig?.colors ?? DEFAULT_GRAPH_COLORS
  );
  const sizeRef = useRef<number>(initialConfig?.pointSize ?? DEFAULT_POINT_SIZE);
  const maskedPointOpacityRef = useRef<number>(
    initialConfig?.maskedPointOpacity ?? DEFAULT_MASKED_OPACITY
  );
  const maskedLinkOpacityRef = useRef<number>(
    initialConfig?.maskedLinkOpacity ?? DEFAULT_MASKED_OPACITY
  );

  useEffect(() => {
    colorsRef.current = initialConfig?.colors ?? DEFAULT_GRAPH_COLORS;
  }, [initialConfig?.colors]);

  useEffect(() => {
    sizeRef.current = initialConfig?.pointSize ?? DEFAULT_POINT_SIZE;
  }, [initialConfig?.pointSize]);

  useEffect(() => {
    maskedPointOpacityRef.current =
      initialConfig?.maskedPointOpacity ?? DEFAULT_MASKED_OPACITY;
  }, [initialConfig?.maskedPointOpacity]);

  useEffect(() => {
    maskedLinkOpacityRef.current =
      initialConfig?.maskedLinkOpacity ?? DEFAULT_MASKED_OPACITY;
  }, [initialConfig?.maskedLinkOpacity]);

  /**
   * The current values, read at call time.
   *
   * Stable: it closes over refs only, so callers can list it in a dependency
   * array without re-creating themselves every render.
   */
  const getRenderConfig = useCallback(
    (): RenderConfigSnapshot => ({
      colors: colorsRef.current,
      size: sizeRef.current,
      maskedPointOpacity: maskedPointOpacityRef.current,
      maskedLinkOpacity: maskedLinkOpacityRef.current,
    }),
    []
  );

  return { getRenderConfig };
}
