/**
 * Joins class names, dropping anything falsy.
 *
 * Lets a conditional class be written inline as `cond && "..."` without
 * leaving "false" or "undefined" in the class attribute.
 */
export const cx = (...parts: Array<string | false | null | undefined>) =>
  parts.filter(Boolean).join(" ");
