import React from "react";
import { exportGraph, analyzeGraph } from "../graph/api/graphs";
import { errMessage } from "../utils/errors";

/**
 * The slice of the File System Access API used here. lib.dom does not declare
 * it, and Firefox and Safari do not implement it, hence the fallback branch in
 * saveBlobToFile.
 */
type SaveFilePickerWindow = Window & {
  showSaveFilePicker?: (options: {
    suggestedName?: string;
    types?: Array<{ description: string; accept: Record<string, string[]> }>;
  }) => Promise<{
    createWritable: () => Promise<{
      write: (data: Blob) => Promise<void>;
      close: () => Promise<void>;
    }>;
  }>;
};

/**
 * Saves a blob through the native save dialog where it exists, otherwise by
 * clicking a temporary download link.
 */
async function saveBlobToFile(
  blob: Blob,
  filename: string,
  description: string,
  accept: Record<string, string[]>
) {
  const picker = window as SaveFilePickerWindow;

  if (picker.showSaveFilePicker) {
    const opts = {
      suggestedName: filename,
      types: [{ description, accept }],
    };
    const handle = await picker.showSaveFilePicker(opts);
    const writable = await handle.createWritable();
    await writable.write(blob);
    await writable.close();
  } else {
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    URL.revokeObjectURL(url);
  }
}

/**
 * Exporting the open graph as JSON or as a standalone HTML page, and running
 * backend analysis on it.
 *
 * Reads nothing but the graph's uuid, so it stays out of the loading hook: all
 * three operations act on a graph that is already open.
 */
export function useGraphExport(currentGraphUUID: string | null) {
  const handleExport = React.useCallback(async () => {
    if (!currentGraphUUID) {
      throw new Error("No graph loaded, cannot export.");
    }

    try {
      const data = await exportGraph(currentGraphUUID);
      const blob = new Blob([JSON.stringify(data, null, 2)], { type: "application/json" });
      await saveBlobToFile(blob, "graph-data.json", "JSON Files", { "application/json": [".json"] });
    } catch (e) {
      throw new Error(errMessage(e, "Failed to export graph from backend."));
    }
  }, [currentGraphUUID]);

  const handleExportHtml = React.useCallback(async () => {
    if (!currentGraphUUID) {
      throw new Error("No graph loaded, cannot export.");
    }

    try {
      const data = await exportGraph(currentGraphUUID);
      // Loaded on demand: this module inlines the whole cosmos bundle
      // (~300 kB) as a string and only the export needs it.
      const { buildStandaloneGraphHtml } = await import(
        "../graph/export/buildStandaloneHtml"
      );
      const html = buildStandaloneGraphHtml(data);
      const blob = new Blob([html], { type: "text/html" });
      const filename = `${(data.name || "graph").replace(/[^a-z0-9_-]+/gi, "_")}.html`;
      await saveBlobToFile(blob, filename, "HTML Files", { "text/html": [".html"] });
    } catch (e) {
      throw new Error(errMessage(e, "Failed to export graph as HTML."));
    }
  }, [currentGraphUUID]);

  const handleAnalyze = React.useCallback(async () => {
    try {
      return await analyzeGraph(currentGraphUUID);
    } catch (e) {
      throw new Error(errMessage(e, "Analyze failed."));
    }
  }, [currentGraphUUID]);

  return { handleExport, handleExportHtml, handleAnalyze };
}
