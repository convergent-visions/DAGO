/** Resolves after `ms`. Used to wait out a zoom animation before measuring. */
export const sleep = (ms: number) =>
  new Promise<void>((resolve) => setTimeout(resolve, ms));
