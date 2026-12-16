import * as React from "react";
import { type Pos } from "./utils";
import { clamp } from "../../utils/math";

type Mode = "collapsed" | "expanded";

/**
 * Keeps the analysis panel pinned to the right edge while the user drags it
 * up and down, and stops it from leaving the viewport.
 *
 * Horizontal position is fixed, so only Y is constrained. How far it may go
 * depends on whether the panel is collapsed: expanded, the whole panel stays
 * visible; collapsed, only `headerSafe` pixels of it have to remain, so a
 * collapsed panel can sit lower than an open one. Dragging near either end
 * snaps to it, within `snapThreshold`.
 *
 * `reclampAfterLayout` waits two animation frames on purpose. Collapsing or
 * expanding animates the height, and clamping against the old height would
 * leave the panel partly off screen.
 */
export function useDockedPanelPosition(opts: {
  collapsed: boolean;
  constraintsRef: React.RefObject<HTMLDivElement | null>;
  panelRef: React.RefObject<HTMLElement | null>;
  margin?: number;
  headerSafe?: number;
  snapThreshold?: number;
}) {
  const {
    collapsed,
    constraintsRef,
    panelRef,
    margin = 16,
    headerSafe = 64,
    snapThreshold = 90,
  } = opts;

  const getRects = React.useCallback(() => {
    const c = constraintsRef.current?.getBoundingClientRect();
    const p = panelRef.current?.getBoundingClientRect();
    return { c, p };
  }, [constraintsRef, panelRef]);

  const clampToViewport = React.useCallback(
    (next: Pos, mode: Mode) => {
      const { c, p } = getRects();
      if (!c || !p) return { x: -margin, y: -margin };

      const viewportH = c.height;
      const panelH = p.height;

      const x = -margin; // dock right
      const maxY = -margin;

      let minY: number;
      if (mode === "collapsed") {
        minY = -(viewportH - headerSafe - margin);
      } else {
        minY = -(viewportH - panelH - margin);
      }

      if (minY > maxY) {
        minY = -(viewportH - headerSafe - margin);
      }

      return { x, y: clamp(next.y, minY, maxY) };
    },
    [getRects, margin, headerSafe]
  );

  const maybeSnapY = React.useCallback(
    (next: Pos) => {
      const { c, p } = getRects();
      if (!c || !p) return next;

      const viewportH = c.height;
      const panelH = p.height;

      const topY = -(viewportH - panelH - margin);
      const bottomY = -margin;

      if (Math.abs(next.y - topY) < snapThreshold) return { ...next, y: topY };
      if (Math.abs(next.y - bottomY) < snapThreshold) return { ...next, y: bottomY };

      return next;
    },
    [getRects, margin, snapThreshold]
  );

  const mode: Mode = collapsed ? "collapsed" : "expanded";

  const clampNow = React.useCallback(
    (pos: Pos) => clampToViewport(pos, mode),
    [clampToViewport, mode]
  );

  const clampAndSnapNow = React.useCallback(
    (pos: Pos) => maybeSnapY(clampToViewport(pos, mode)),
    [clampToViewport, maybeSnapY, mode]
  );

  const reclampAfterLayout = React.useCallback(
    (setPos: React.Dispatch<React.SetStateAction<Pos>>) => {
      requestAnimationFrame(() => {
        requestAnimationFrame(() => {
          setPos((p) => clampNow(p));
        });
      });
    },
    [clampNow]
  );

  return {
    clampNow,
    clampAndSnapNow,
    reclampAfterLayout,
  };
}
