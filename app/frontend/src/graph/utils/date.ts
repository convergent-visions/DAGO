/**
 * Formats an ISO date for display in the current locale. Returns an empty
 * string for no input and the raw input back when it is not a parseable date,
 * so a malformed value from the backend is shown rather than "Invalid Date".
 */
export function formatDate(iso?: string) {
  if (!iso) return "";
  const d = new Date(iso);
  if (Number.isNaN(d.getTime())) return iso;
  return d.toLocaleDateString();
}
