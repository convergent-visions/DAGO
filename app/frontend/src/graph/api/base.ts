/**
 * Every backend call goes through this prefix. In development Vite proxies it
 * to the python-backend container, so the app cannot reach the API when the
 * dev server runs outside docker compose.
 */
export const API_BASE = "/api";

export type ApiError = {
  message: string;
  status: number;
};

/**
 * Pulls a human-readable message out of a failed response, trying the `error`
 * then `message` field, and falling back to the status code when the body is
 * missing or is not JSON.
 */
async function parseErrorMessage(res: Response): Promise<string> {
  try {
    const body = await res.json();
    if (body?.error && typeof body.error === "string") return body.error;
    if (body?.message && typeof body.message === "string") return body.message;
  } catch {
    // ignore
  }
  return `HTTP ${res.status}`;
}

/**
 * Fetches JSON and turns any non-2xx response into a thrown Error carrying the
 * backend's own message, so callers only need a try/catch and never inspect
 * status codes. Does not validate the payload against `T`.
 */
export async function fetchJson<T>(url: string, init?: RequestInit): Promise<T> {
  const res = await fetch(url, init);
  if (!res.ok) {
    const msg = await parseErrorMessage(res);
    throw new Error(msg);
  }
  return (await res.json()) as T;
}
