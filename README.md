<p align="center">
  <img src="app/frontend/public/favicon.svg" alt="DAGO logo" width="72" height="72" />
</p>

<h1 align="center">DAGO</h1>

<p align="center">
  <strong>Interactive visualization and layout of large Directed Acyclic Graphs</strong><br />
  Built for exploring Gene Ontology (<a href="https://geneontology.org/docs/ontology-documentation/">GO</a>) hierarchies in the browser.
</p>

---

DAGO is a web application for laying out, searching, and analyzing large directed acyclic graphs, with first-class support for Gene Ontology (`.obo`) files. Researchers can navigate from top-level biological concepts down to specific terms, inspect term metadata and relationships, annotate graphs with favorites and comments, and persist or export customized views.

## Layouts

DAGO provides two complementary layout engines tailored to DAG hierarchies:

| Hierarchical layout | Radial layout |
| :---: | :---: |
| ![DAGO hierarchical layout](docs/images/layout-hierarchical.png) | ![DAGO radial layout](docs/images/layout-radial.png) |
| Arranges terms by DAG depth and groups subtrees into spatial regions. | Places the root term at the center and arranges descendant levels on concentric rings. |

### Interactive walkthrough

![DAGO application demonstration](docs/gifs/demo.gif)

## Key Features

- **Gene Ontology import** — Upload `.obo` files from the [GO downloads page](https://geneontology.org/docs/download-ontology/) and select **Biological Process**, **Molecular Function**, or **Cellular Component**.
  > **Note:** DAGO currently imports **`is_a` relationships only**. Other relations present in an `.obo` file (such as `part_of` or regulatory links) are excluded from the displayed graph.
- **Interactive WebGL exploration** — Powered by `@cosmograph/cosmos` for responsive pan, zoom, neighborhood inspection, and metadata search across term names, GO IDs, and definitions.
- **Hierarchical layout tuning** — Adjust layout parameters on a loaded graph via the change-view dialog:
  | Setting | Effect |
  |---|---|
  | **Layout width** | Adjusts horizontal space allocated to coloured groups |
  | **Minimum level spacing** | Sets the minimum vertical distance between adjacent levels |
  | **Subgroup spacing** | Controls horizontal spacing between nested subgroups |
- **Annotations & structural analysis** — Mark favorite terms, attach comments, and run basic DAG metrics.
- **Persistence & export** — Save graphs to MongoDB (with optional password-protected groups and configurable TTL expiry for ungrouped graphs), export as DAGO JSON (topology, metadata, and coordinates — not OBO or official GO JSON), or export as a standalone interactive HTML file.

## Architecture

```mermaid
flowchart LR
    User["Browser"] --> Frontend["Frontend<br/>React + TypeScript + Cosmograph<br/>"]
    Frontend -- "HTTP / NDJSON" --> PyBackend["Python Backend<br/>Flask + Gunicorn + graph-tool<br/>(API, OBO parsing)"]
    PyBackend -- "gRPC / Protobuf" --> CppBackend["C++ Layout Service<br/><br/>(Hierarchical layout)"]
    PyBackend -- "PyMongo" --> Mongo[("MongoDB<br/>Graphs & Groups")]
```

## Quick Start

### Local stack (Docker Compose)

Install Docker with Docker Compose support, clone with submodules, and start the stack:

```bash
git clone --recurse-submodules https://github.com/convergent-visions/DAGO.git
cd DAGO
docker compose up --build
```

Once the services are healthy, open [http://localhost:30306](http://localhost:30306).

### Production deployment

Copy `.env.example` to `.env`, set your MongoDB credentials and deployment options, and launch the production stack:

```bash
cp .env.example .env
# Edit .env with your credentials and settings
docker compose -f docker-compose.prod.yml --env-file .env up -d --build
```

The production frontend (served by Nginx with `/api/` proxied to `python-backend`) is exposed on `http://localhost:8080` by default (configurable via `FRONTEND_PORT` in `.env`).

## Development

To install the `pre-commit` formatting and linting hooks once after cloning:

```bash
./scripts/setup.sh
```

## Third-Party Licenses & Attribution

Bundled frontend dependencies use permissive licenses (predominantly MIT and ISC). During a production build, their full license notices are collected into `THIRD-PARTY-LICENSES.txt` alongside the app (served at `THIRD-PARTY-LICENSES.txt`, e.g. `http://localhost:30306/THIRD-PARTY-LICENSES.txt` locally).

To regenerate the notice file without a full build:

```bash
cd app/frontend && npm run licenses
```

## Contributors & Feedback

Report bugs or feature suggestions via [GitHub Issues](https://github.com/convergent-visions/DAGO/issues).

DAGO is developed by:

- [Jakub Grześ](https://github.com/jgrzes)
- [Jan Masternak](https://github.com/janmast1o)
- [Tomasz Smyda](https://github.com/tsmyda)

and supervised by:
- [Paweł Szczerbiak](https://github.com/PawelSzczerbiak)
