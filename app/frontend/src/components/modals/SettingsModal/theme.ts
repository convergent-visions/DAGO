import { DEFAULT_BACKGROUND_BY_THEME } from "../../../graph/config";
import type { Theme } from "./types";

/**
 * The theme the user chose on a previous visit, or null if they never did.
 *
 * Anything other than "dark" or "light" in storage counts as never chosen, so
 * a stale or hand-edited value cannot put the app in an unknown theme.
 */
export function readStoredTheme(): Theme | null {
  if (typeof window === "undefined") return null;
  const v = window.localStorage.getItem("theme");
  return v === "dark" || v === "light" ? v : null;
}

/** Whether the operating system asks for a dark theme. Dark if it will not say. */
export function systemPrefersDark(): boolean {
  if (typeof window === "undefined") return true;
  return window.matchMedia?.("(prefers-color-scheme: dark)")?.matches ?? true;
}

/**
 * The theme currently rendered, read back from the document.
 *
 * Note that this module deals in three separate notions of theme: the stored
 * preference, the system preference, and this one, what is actually on screen.
 * This is the one to ask when the answer has to match what the user sees.
 */
export function getActiveTheme(): Theme {
  return document.documentElement.classList.contains("dark") ? "dark" : "light";
}

/**
 * Switches the rendered theme by toggling the `dark` class on the root element.
 *
 * That class is what every `dark:` utility in the app keys off, so this one
 * line is the whole theme switch. Writes to the DOM and nothing else; pair it
 * with persistTheme to make the choice outlast the session.
 */
export function applyThemeToDom(theme: Theme) {
  const root = document.documentElement;
  if (theme === "dark") root.classList.add("dark");
  else root.classList.remove("dark");
}

/** Remembers the chosen theme for the next visit. */
export function persistTheme(theme: Theme) {
  window.localStorage.setItem("theme", theme);
}

/** The canvas background colour that goes with a theme, before any override. */
export const getDefaultBackgroundForTheme = (theme: Theme) =>
  theme === "light"
    ? DEFAULT_BACKGROUND_BY_THEME.light
    : DEFAULT_BACKGROUND_BY_THEME.dark;
