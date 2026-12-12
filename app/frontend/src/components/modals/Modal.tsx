import type { ReactNode } from "react";
import { AnimatePresence, motion } from "framer-motion";
import { useEscapeKey } from "../../hooks/useEscapeKey";

/**
 * Stacking tiers, so modals no longer pick raw z-index values each.
 *
 * `loading` deliberately sits below the sidebars, which are z-40, because the
 * loading overlay is shown while the sidebars are hidden anyway. `toast` sits
 * above everything: it reports failures of the dialog underneath it.
 */
export const MODAL_LAYER_CLASS = {
  loading: "z-50",
  dialog: "z-1000",
  toast: "z-2000",
} as const;

export type ModalLayer = keyof typeof MODAL_LAYER_CLASS;

type ModalProps = {
  /** Mounts the modal. Closing keeps it mounted until the exit animation ends. */
  open: boolean;
  /** Called on Escape, and on backdrop click when `closeOnBackdropClick`. */
  onClose?: () => void;
  /**
   * Set false to ignore Escape while a blocking request is in flight, so the
   * user cannot dismiss a dialog mid-save.
   */
  escapeEnabled?: boolean;
  /** Off by default: most dialogs here hold form state worth protecting. */
  closeOnBackdropClick?: boolean;
  layer?: ModalLayer;
  /** Classes for the card. Pass the width and max-height; the rest is shared. */
  cardClassName?: string;
  /** id of the heading that names this dialog, for screen readers. */
  ariaLabelledBy?: string;
  children: ReactNode;
};

const CARD_BASE_CLASS = [
  "relative rounded-2xl border shadow-2xl p-5 flex flex-col",
  "border-black/10 bg-white/95 text-gray-900 shadow-black/10",
  "dark:border-white/10 dark:bg-linear-to-b dark:from-zinc-900/95 dark:to-zinc-950/95",
  "dark:text-gray-100 dark:shadow-black/80",
].join(" ");

/**
 * The shared dialog shell: a dimmed, blurred backdrop with a centred card,
 * fade in and out on the backdrop and a spring scale on the card.
 *
 * Replaces the copy of this markup that every modal used to carry. Escape
 * handling comes from useEscapeKey, which keeps a stack, so a modal opened on
 * top of another closes only itself.
 *
 * Does not trap focus or restore it on close. That gap predates this component;
 * it is worth fixing, but doing it here would change behaviour for every dialog
 * at once.
 */
export function Modal({
  open,
  onClose,
  escapeEnabled = true,
  closeOnBackdropClick = false,
  layer = "dialog",
  cardClassName = "",
  ariaLabelledBy,
  children,
}: ModalProps) {
  useEscapeKey(open && escapeEnabled && Boolean(onClose), () => onClose?.());

  return (
    <AnimatePresence>
      {open && (
        <motion.div
          className={`fixed inset-0 ${MODAL_LAYER_CLASS[layer]} flex items-center justify-center backdrop-blur-sm bg-black/30 dark:bg-black/70`}
          initial={{ opacity: 0 }}
          animate={{ opacity: 1 }}
          exit={{ opacity: 0 }}
          role="dialog"
          aria-modal="true"
          aria-labelledby={ariaLabelledBy}
          onClick={
            closeOnBackdropClick && onClose ? () => onClose() : undefined
          }
        >
          <motion.div
            initial={{ scale: 0.9, opacity: 0 }}
            animate={{ scale: 1, opacity: 1 }}
            exit={{ scale: 0.9, opacity: 0 }}
            transition={{ type: "spring", stiffness: 220, damping: 20 }}
            className={`${CARD_BASE_CLASS} ${cardClassName}`}
            // Clicks inside the card must not reach the backdrop handler.
            onClick={(event) => event.stopPropagation()}
          >
            {children}
          </motion.div>
        </motion.div>
      )}
    </AnimatePresence>
  );
}

export default Modal;
