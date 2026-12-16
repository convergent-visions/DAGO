import React, { useCallback, useEffect, useRef } from "react";
import type { Graph } from "@cosmograph/cosmos";
import { findGraphCanvas, dispatchCanvasMouseEvent } from "../graph/dom/canvas";

/** How far the pointer must move before the tooltip hand-off starts a drag. */
const DRAG_START_THRESHOLD_PX = 3;
/** The same threshold squared, so the drag check can skip a square root. */
const DRAG_START_THRESHOLD_PX2 = DRAG_START_THRESHOLD_PX * DRAG_START_THRESHOLD_PX;

/**
 * Lets a node be dragged by its tooltip.
 *
 * Cosmos exposes no API for starting a drag, so the gesture is replayed to the
 * canvas as the mouse events Cosmos listens for. That is the whole reason this
 * code is awkward, and why it is worth keeping in one place.
 *
 * The seven refs here are private to this hook. Three things cross its
 * boundary, and all three are deliberate:
 *
 * - `startDragFromTooltip`, called from the tooltip's pointerdown
 * - `isDragActive`, so the hover handler can stay quiet mid-drag
 * - `notifyCosmosDragStarted`, so Cosmos's own onDragStart can report that a
 *   drag began by some other route
 *
 * It schedules nothing itself: the tooltip recompute owns its animation frame
 * and this hook only requests and cancels.
 */
export function useTooltipDragBridge(params: {
  graphRef: React.RefObject<HTMLDivElement | null>;
  graphInstance: React.MutableRefObject<Graph | null>;
  requestTooltipsRecompute: () => void;
  cancelTooltipsRecompute: () => void;
  recomputeTooltipsPositions: () => void;
}) {
  const {
    graphRef,
    graphInstance,
    requestTooltipsRecompute,
    cancelTooltipsRecompute,
    recomputeTooltipsPositions,
  } = params;

  const dragActiveRef = useRef(false);
  const dragCanvasRef = useRef<HTMLCanvasElement | null>(null);

  /** Handshake: wait until Cosmos confirms hover over the target point. */
  const targetIndexRef = useRef<number | null>(null);
  const nativeDragStartedRef = useRef(false);

  /** For the movement threshold and for a stable release position. */
  const startClientRef = useRef<[number, number] | null>(null);
  const lastClientRef = useRef<[number, number] | null>(null);

  /** Node screen position when the gesture began, in client coordinates. */
  const nodeClientRef = useRef<[number, number] | null>(null);

  const clearBridgeState = useCallback(() => {
    dragActiveRef.current = false;
    dragCanvasRef.current = null;

    targetIndexRef.current = null;

    startClientRef.current = null;
    lastClientRef.current = null;

    nativeDragStartedRef.current = false;
    nodeClientRef.current = null;
  }, []);

  /** True while a tooltip drag is in progress, for callers that must stand down. */
  const isDragActive = useCallback(() => dragActiveRef.current, []);

  /** Records that Cosmos started a drag, so this hook does not start a second one. */
  const notifyCosmosDragStarted = useCallback(() => {
    nativeDragStartedRef.current = true;
  }, []);

  const startDragFromTooltip = useCallback(
    (index: number, e: React.PointerEvent) => {
      const g = graphInstance.current;
      const canvas = findGraphCanvas(graphRef.current);
      if (!g || !canvas) return;

      e.preventDefault();
      e.stopPropagation();

      // Keep receiving pointer events even if the cursor leaves the tooltip.
      (e.currentTarget as HTMLElement).setPointerCapture?.(e.pointerId);

      dragActiveRef.current = true;
      dragCanvasRef.current = canvas;

      targetIndexRef.current = index;
      nativeDragStartedRef.current = false;

      startClientRef.current = [e.clientX, e.clientY];
      lastClientRef.current = [e.clientX, e.clientY];

      // Where the press has to land to grab the node rather than the background.
      const positions = g.getPointPositions();
      const i = index * 2;
      if (i + 1 >= positions.length) {
        clearBridgeState();
        return;
      }

      const [nodeLocalX, nodeLocalY] = g.spaceToScreenPosition([
        positions[i],
        positions[i + 1],
      ]);

      const rect = canvas.getBoundingClientRect();
      nodeClientRef.current = [rect.left + nodeLocalX, rect.top + nodeLocalY];

      // Primes Cosmos hover detection so the first real drag attaches to the
      // node instead of panning the background. The move is sent twice on
      // purpose, not by accident: one event does not reliably latch the hover.
      const [nx, ny] = nodeClientRef.current;
      dispatchCanvasMouseEvent(canvas, "mousemove", { clientX: nx, clientY: ny, buttons: 0 });
      dispatchCanvasMouseEvent(canvas, "mousemove", { clientX: nx, clientY: ny, buttons: 0 });
    },
    [clearBridgeState, graphInstance, graphRef]
  );

  useEffect(() => {
    const startNativeDragIfNeeded = (canvas: HTMLCanvasElement) => {
      if (nativeDragStartedRef.current) return;

      const nodeClient = nodeClientRef.current;
      if (!nodeClient) return;

      const [nx, ny] = nodeClient;

      // Stronger hover priming right before mousedown: Cosmos hover detection
      // may run only every few frames.
      for (let k = 0; k < 3; k++) {
        dispatchCanvasMouseEvent(canvas, "mousemove", { clientX: nx, clientY: ny, buttons: 0 });
      }

      dispatchCanvasMouseEvent(canvas, "mousedown", {
        clientX: nx,
        clientY: ny,
        button: 0,
        buttons: 1,
      });

      nativeDragStartedRef.current = true;
    };

    const onMove = (ev: PointerEvent) => {
      if (!dragActiveRef.current) return;
      const canvas = dragCanvasRef.current;
      if (!canvas) return;

      lastClientRef.current = [ev.clientX, ev.clientY];

      // Before the native drag begins, wait for enough movement.
      if (!nativeDragStartedRef.current) {
        const start = startClientRef.current;
        if (!start) return;

        const dx = ev.clientX - start[0];
        const dy = ev.clientY - start[1];
        if (dx * dx + dy * dy < DRAG_START_THRESHOLD_PX2) {
          return; // still a click, not a drag
        }

        startNativeDragIfNeeded(canvas);
      }

      dispatchCanvasMouseEvent(canvas, "mousemove", {
        clientX: ev.clientX,
        clientY: ev.clientY,
        buttons: 1,
      });

      requestTooltipsRecompute();
    };

    const onUp = (ev: PointerEvent) => {
      if (!dragActiveRef.current) return;
      const canvas = dragCanvasRef.current;

      // If the drag never started the user only clicked, so no mouseup is sent:
      // that would read as an accidental pan or snap.
      if (canvas && nativeDragStartedRef.current) {
        const release = lastClientRef.current ?? [ev.clientX, ev.clientY];
        const [x, y] = release;

        dispatchCanvasMouseEvent(canvas, "mousemove", { clientX: x, clientY: y, buttons: 0 });

        dispatchCanvasMouseEvent(canvas, "mouseup", {
          clientX: x,
          clientY: y,
          button: 0,
          buttons: 0,
        });
      }

      clearBridgeState();
      recomputeTooltipsPositions();
    };

    window.addEventListener("pointermove", onMove, { passive: true, capture: true });
    window.addEventListener("pointerup", onUp, { passive: true, capture: true });
    window.addEventListener("pointercancel", onUp, { passive: true, capture: true });

    return () => {
      window.removeEventListener("pointermove", onMove, { capture: true });
      window.removeEventListener("pointerup", onUp, { capture: true });
      window.removeEventListener("pointercancel", onUp, { capture: true });

      cancelTooltipsRecompute();
    };
  }, [
    cancelTooltipsRecompute,
    clearBridgeState,
    recomputeTooltipsPositions,
    requestTooltipsRecompute,
  ]);

  return { startDragFromTooltip, isDragActive, notifyCosmosDragStarted };
}
