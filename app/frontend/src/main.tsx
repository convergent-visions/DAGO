import ReactDOM from "react-dom/client";
import App from "./App.tsx";
import "./style.css";

const container = document.getElementById("root");
if (!container) {
  throw new Error('Root element "#root" is missing from index.html.');
}

// No StrictMode here. Its double mount recreates the cosmos instance and the
// second WebGL context fails on its framebuffer, which throws from a render
// effect and blanks the whole app. Turn it back on once the graph engine
// survives a remount.
ReactDOM.createRoot(container).render(<App />);
