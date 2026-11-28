import { StrictMode } from "react";
import ReactDOM from "react-dom/client";
import App from "./App.tsx";
import "./style.css";

const container = document.getElementById("root");
if (!container) {
  throw new Error('Root element "#root" is missing from index.html.');
}

ReactDOM.createRoot(container).render(
  <StrictMode>
    <App />
  </StrictMode>
);
