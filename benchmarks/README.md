# Benchmarks

Benchmark scripts for measuring wall-clock layout computation time of DAGO's radial (Python / `graph-tool`) and hierarchical (C++ gRPC service) layout pipelines.

## Scripts

| Script | Purpose |
|---|---|
| [`benchmark_go_basic.py`](benchmark_go_basic.py) | Benchmarks radial and hierarchical layouts across Gene Ontology namespaces (`biological_process`, `molecular_function`, `cellular_component`) from an `.obo` file. |
| [`benchmark_synthetic.py`](benchmark_synthetic.py) | Generates random DAGs over a range of vertex counts (`V`) at a fixed edge density and benchmarks both layout engines. |
| [`fit_and_plot_from_csv.py`](fit_and_plot_from_csv.py) | Fits least-squares trends (linear for radial, quadratic for hierarchical) to a benchmark CSV and exports optional trend CSVs and plots. |

## Usage

### Gene Ontology benchmark

```bash
PYTHONPATH=app/python-backend/src:/opt/generated-proto python benchmarks/benchmark_go_basic.py \
  --obo-path app/python-backend/data/go-basic.obo \
  --reps 3 \
  --out go_basic_benchmark.csv \
  --plot --plot-out go_basic_benchmark.png
```

Pass `--draw-layouts --draw-out-dir debug_go_layouts` to save matplotlib debug renderings of computed layouts.

### Synthetic DAG scaling benchmark

```bash
PYTHONPATH=app/python-backend/src:/opt/generated-proto python benchmarks/benchmark_synthetic.py \
  --v "100:4000:500" \
  --density 0.0008 \
  --reps 3 \
  --out synthetic_benchmark.csv \
  --plot --plot-out synthetic_benchmark.png
```

`--v` accepts either a comma-separated list (`"100,200,500"`) or an inclusive range (`"start:stop:step"`).

### Trend fitting from CSV

```bash
python benchmarks/fit_and_plot_from_csv.py \
  --csv synthetic_benchmark.csv \
  --export-trend synthetic_trends.csv \
  --plot-out synthetic_trends.png
```
