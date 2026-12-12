/**
 * Finds the canvas Cosmos renders into.
 *
 * Cosmos decides where to mount it, so this looks inside the container first,
 * then its parent, and finally falls back to the first canvas in the document.
 */
export function findGraphCanvas(
  container: HTMLElement | null
): HTMLCanvasElement | null {
  const inContainer = container?.querySelector("canvas") as HTMLCanvasElement | null;
  if (inContainer) return inContainer;

  const inParent = container?.parentElement?.querySelector(
    "canvas"
  ) as HTMLCanvasElement | null;
  if (inParent) return inParent;

  return document.querySelector("canvas");
}

export type CanvasMouseEventType = "mousemove" | "mousedown" | "mouseup";

/**
 * Sends a synthetic mouse event to the canvas.
 *
 * This is how the tooltip drag hand-off talks to Cosmos: it exposes no API for
 * starting a drag, so the gesture is replayed as the mouse events it listens
 * for.
 */
export function dispatchCanvasMouseEvent(
  canvas: HTMLCanvasElement,
  type: CanvasMouseEventType,
  args: { clientX: number; clientY: number; button?: number; buttons?: number }
): void {
  canvas.dispatchEvent(
    new MouseEvent(type, {
      bubbles: true,
      cancelable: true,
      view: window,
      clientX: args.clientX,
      clientY: args.clientY,
      button: args.button ?? 0,
      buttons: args.buttons ?? 0,
    })
  );
}
