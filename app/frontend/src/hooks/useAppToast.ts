import { useCallback, useState } from "react";

/** The two kinds of toast the app raises. */
export type ToastKind = "error" | "info";

/** The toast currently on screen, or a closed one. */
export type ToastState = {
  open: boolean;
  kind: ToastKind;
  title?: string;
  message: string;
};

const initial: ToastState = {
  open: false,
  kind: "info",
  message: "",
};

/**
 * Owns the one message dialog the app shows at a time.
 *
 * A later message replaces whatever is on screen rather than queueing: these
 * report the outcome of something the user just did, so the newest is the one
 * worth reading.
 */
export function useAppToast() {
  const [toast, setToast] = useState<ToastState>(initial);

  const closeToast = useCallback(() => {
    setToast((t) => ({ ...t, open: false }));
  }, []);

  const showToast = useCallback(
    (kind: ToastKind, message: string, title?: string) => {
      setToast({ open: true, kind, message, title });
    },
    []
  );

  const showError = useCallback(
    (message: string, title?: string) => showToast("error", message, title),
    [showToast]
  );

  const showInfo = useCallback(
    (message: string, title?: string) => showToast("info", message, title),
    [showToast]
  );

  return { toast, showToast, showError, showInfo, closeToast };
}
