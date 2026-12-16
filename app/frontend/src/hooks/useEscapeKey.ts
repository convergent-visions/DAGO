import { useEffect, useRef } from "react";

type EscapeHandler = () => void;

// Only the handler on top fires, so a modal opened over another one closes
// just itself.
const handlerStack: EscapeHandler[] = [];

function handleDocumentKeyDown(event: KeyboardEvent): void {
  if (event.key !== "Escape") return;

  const topmost = handlerStack[handlerStack.length - 1];
  if (!topmost) return;

  event.stopPropagation();
  topmost();
}

/**
 * Closes something on Escape. Pass the open state as `active`.
 *
 * `onEscape` may change between renders without re-registering the listener,
 * and only the handler registered last fires, so a dialog opened over another
 * one closes just itself.
 */
export function useEscapeKey(active: boolean, onEscape: EscapeHandler): void {
  const onEscapeRef = useRef(onEscape);
  onEscapeRef.current = onEscape;

  useEffect(() => {
    if (!active) return;

    const handler: EscapeHandler = () => onEscapeRef.current();

    if (handlerStack.length === 0) {
      document.addEventListener("keydown", handleDocumentKeyDown);
    }
    handlerStack.push(handler);

    return () => {
      const index = handlerStack.lastIndexOf(handler);
      if (index !== -1) handlerStack.splice(index, 1);

      if (handlerStack.length === 0) {
        document.removeEventListener("keydown", handleDocumentKeyDown);
      }
    };
  }, [active]);
}

export default useEscapeKey;
