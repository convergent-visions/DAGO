/**
 * Turns an unknown thrown value into a message worth showing, falling back when
 * the value carries nothing useful.
 */
export function errMessage(error: unknown, fallback: string) {
  if (error instanceof Error) return error.message || fallback;
  if (typeof error === "string") return error;
  return fallback;
}

/**
 * True when a thrown value means the user dismissed a file dialog rather than
 * something going wrong, so the caller can stay silent instead of showing a
 * failure.
 *
 * Browsers report the dismissal as an AbortError, but a cancelled request on
 * the way to the dialog surfaces only in the message, so both forms count.
 */
export function isUserAbort(error: unknown) {
  if (error instanceof DOMException && error.name === "AbortError") return true;
  if (error instanceof Error && error.name === "AbortError") return true;

  return (
    typeof error === "object" &&
    error !== null &&
    "message" in error &&
    String(error.message).includes("The user aborted a request")
  );
}
