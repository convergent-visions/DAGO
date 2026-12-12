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
