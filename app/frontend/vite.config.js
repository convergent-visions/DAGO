import { defineConfig } from "vite";
import react from "@vitejs/plugin-react";
import tailwindcss from "@tailwindcss/vite";

export default defineConfig({
  plugins: [react(), tailwindcss()],
  build: {
    rollupOptions: {
      output: {
        // Heavy deps in their own chunks so they stay cached between deploys.
        manualChunks: {
          "vendor-react": ["react", "react-dom", "react-dom/client"],
          "vendor-cosmos": ["@cosmograph/cosmos"],
          "vendor-motion": ["framer-motion"],
        },
      },
    },
  },
  server: {
    proxy: {
      "/api": {
        target: "http://python-backend:30301",
        changeOrigin: true,
        secure: false,
        rewrite: (p) => p.replace(/^\/api/, ""),
      },
    },
  },
});
