import { useEffect, useRef, useState } from "react";
import { clamp } from "../utils/math";

type ResizableSidebarOptions = {
  /** Whether the sidebar is open. The caller owns this, controlled or not. */
  expanded: boolean;
  /** Which screen edge the sidebar is docked to; decides the drag direction. */
  side: "left" | "right";
  /** Width while collapsed, in px. Not persisted. */
  collapsedWidth: number;
  /** Narrowest and widest the user may drag it, in px. */
  minWidth: number;
  maxWidth: number;
  /** Width to open at the first time, before anything is stored. */
  defaultWidth: number;
  /** localStorage key the expanded width is remembered under. */
  storageKey: string;
};

/**
 * Width, collapse and mouse-drag resizing for a docked sidebar.
 *
 * The expanded width survives reloads via localStorage and is restored clamped,
 * so narrowing the allowed range in code cannot leave a stored width out of
 * bounds. Collapsing does not overwrite it: collapse sets the width to
 * `collapsedWidth` and reopening returns to the remembered width.
 *
 * `side` only flips the sign of the drag delta. A left sidebar carries its
 * handle on its right edge, so dragging right widens it; a right sidebar is the
 * mirror image, and dragging right narrows it.
 *
 * Resizing listens on window rather than the handle, so the drag survives the
 * cursor leaving the element, and it sets body cursor and user-select for the
 * duration so the page does not select text mid-drag. Both are restored on
 * mouseup and when the hook unmounts mid-drag.
 *
 * Returns `isResizing` so the caller can drop its width transition while
 * dragging; keeping it makes the sidebar lag behind the cursor.
 */
export function useResizableSidebar({
  expanded,
  side,
  collapsedWidth,
  minWidth,
  maxWidth,
  defaultWidth,
  storageKey,
}: ResizableSidebarOptions) {
  const [width, setWidth] = useState<number>(
    expanded ? defaultWidth : collapsedWidth
  );
  const [isResizing, setIsResizing] = useState(false);

  const lastExpandedWidthRef = useRef<number>(defaultWidth);
  const startXRef = useRef(0);
  const startWidthRef = useRef(0);

  // Restore the remembered width once, on mount.
  useEffect(() => {
    const saved = localStorage.getItem(storageKey);
    const restored = saved
      ? clamp(Number(saved), minWidth, maxWidth)
      : defaultWidth;

    lastExpandedWidthRef.current = restored;
    if (expanded) setWidth(restored);
    // Mount only: a later range or key change must not resize the sidebar
    // under the user.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, []);

  // Follow the caller's expanded flag.
  useEffect(() => {
    setWidth(
      expanded
        ? clamp(lastExpandedWidthRef.current, minWidth, maxWidth)
        : collapsedWidth
    );
  }, [expanded, collapsedWidth, minWidth, maxWidth]);

  // Remember the expanded width, never the collapsed one.
  useEffect(() => {
    if (!expanded) return;
    localStorage.setItem(storageKey, String(width));
  }, [width, expanded, storageKey]);

  const startResize = (clientX: number) => {
    if (!expanded) return;

    setIsResizing(true);
    startXRef.current = clientX;
    startWidthRef.current = width;

    document.body.style.cursor = "col-resize";
    document.body.style.userSelect = "none";
  };

  useEffect(() => {
    if (!isResizing) return;

    const directionSign = side === "left" ? 1 : -1;

    const releaseBodyStyles = () => {
      document.body.style.cursor = "";
      document.body.style.userSelect = "";
    };

    const onMouseMove = (event: MouseEvent) => {
      const dx = (event.clientX - startXRef.current) * directionSign;
      const nextWidth = clamp(startWidthRef.current + dx, minWidth, maxWidth);

      setWidth(nextWidth);
      lastExpandedWidthRef.current = nextWidth;
    };

    const onMouseUp = () => {
      setIsResizing(false);
      releaseBodyStyles();
    };

    window.addEventListener("mousemove", onMouseMove);
    window.addEventListener("mouseup", onMouseUp);

    return () => {
      window.removeEventListener("mousemove", onMouseMove);
      window.removeEventListener("mouseup", onMouseUp);
      // Unmounting mid-drag would otherwise leave the whole page stuck with a
      // col-resize cursor and no text selection.
      releaseBodyStyles();
    };
  }, [isResizing, side, minWidth, maxWidth]);

  return { width, isResizing, startResize };
}
