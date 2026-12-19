"""Regression tests for radial layout, DAG analysis, and graph utilities."""

from __future__ import annotations

import io
import json

import networkx as nx
import numpy as np
import pytest
from conftest import make_graph
from generate_graph_structure import RADIUS, make_graph_structure, update_min_dists
from graph_analysis import analyze_dag_basic, compute_hierarchy_levels
from graph_utils import (
    EMPTY_PROPERTY_FIELD,
    build_graph_from_json_contents,
    build_graph_from_txt,
    build_gt_graph_from_graph_dict,
    convert_obo_to_gt_grah,
    convert_obo_to_gt_graph,
    convert_to_json_parsable_representation,
    filter_graph_by_root,
    load_graph_from_uploaded_file,
)


def _diamond_graph():
    # 0 -> 1, 0 -> 2, 1 -> 3, 2 -> 3
    g = make_graph()
    v = [g.add_vertex() for _ in range(4)]
    g.add_edge(v[0], v[1])
    g.add_edge(v[0], v[2])
    g.add_edge(v[1], v[3])
    g.add_edge(v[2], v[3])
    return g


def test_update_min_dists_tie_breaking_prefers_newly_found() -> None:
    current = np.array([(2, 0), (1, 0), (5, 0)], dtype=object)
    newly = np.array([(2, 9), (3, 9), (1, 9)], dtype=object)
    merged = update_min_dists(current, newly)
    # Tie at index 0 -> newly_found wins; index 1 keeps current; index 2 takes newly.
    assert [tuple(row) for row in merged] == [(2, 9), (1, 0), (1, 9)]


def test_make_graph_structure_single_root_and_cycle_recovery() -> None:
    g = _diamond_graph()
    positions = make_graph_structure(g)
    assert len(positions) == 4
    # All shifted coordinates must be non-negative (or 0 minimum per axis).
    xs = [float(x) for x, _ in positions]
    ys = [float(y) for _, y in positions]
    assert min(xs) == pytest.approx(0.0, abs=1e-9)
    assert min(ys) == pytest.approx(0.0, abs=1e-9)

    # Pure cycle (no in-degree 0 roots) is recovered via inf-distance fixup.
    cycle = make_graph()
    c = [cycle.add_vertex() for _ in range(3)]
    cycle.add_edge(c[0], c[1])
    cycle.add_edge(c[1], c[2])
    cycle.add_edge(c[2], c[0])
    cycle_pos = make_graph_structure(cycle)
    assert len(cycle_pos) == 3
    # Distance between root c[0] and child c[1] should be RADIUS.
    dist_01 = np.hypot(
        cycle_pos[1][0] - cycle_pos[0][0], cycle_pos[1][1] - cycle_pos[0][1]
    )
    assert dist_01 == pytest.approx(RADIUS)


def test_analyze_dag_basic_and_hierarchy_levels() -> None:
    g = _diamond_graph()
    # Add an isolated vertex 4.
    g.add_vertex()

    levels = compute_hierarchy_levels(g)
    assert levels == {0: 2, 1: 2, 2: 1}

    stats = analyze_dag_basic(g, top_k=2)
    assert stats["n_vertices"] == 5
    assert stats["n_edges"] == 4
    assert stats["roots"] == {"count": 2, "pct": 40.0}
    assert stats["sinks"] == {"count": 2, "pct": 40.0}
    assert stats["isolated_vertices"] == 1
    assert stats["multi_parent"] == {"count": 1, "pct": 20.0}
    assert stats["multi_child"] == {"count": 1, "pct": 20.0}
    assert stats["chain_vertices"] == {"count": 2, "pct": 40.0}
    assert stats["top_in_degree_vertices"][0] == {"vertex": 3, "in_degree": 2}
    assert stats["top_out_degree_vertices"][0] == {"vertex": 0, "out_degree": 2}
    assert stats["max_possible_edges"] == 10.0
    assert stats["density"] == pytest.approx(0.4)


def test_convert_to_json_parsable_representation() -> None:
    class FakeVector_string(list):
        pass

    assert convert_to_json_parsable_representation("abc") == "abc"
    assert convert_to_json_parsable_representation(np.int64(7)) == 7
    assert type(convert_to_json_parsable_representation(np.int64(7))) is int
    assert convert_to_json_parsable_representation(np.float32(2.5)) == 2.5
    assert type(convert_to_json_parsable_representation(np.float32(2.5))) is float
    assert convert_to_json_parsable_representation(FakeVector_string(["a", "b"])) == [
        "a",
        "b",
    ]


def test_convert_obo_to_gt_graph_and_filter_by_root() -> None:
    assert convert_obo_to_gt_grah is convert_obo_to_gt_graph
    g_nx = nx.MultiDiGraph()
    g_nx.add_node("GO:0001", name="root_bp", namespace="biological_process")
    g_nx.add_node("GO:0002", name="child_bp", namespace="biological_process")
    g_nx.add_node("GO:0003", name="other_mf", namespace="molecular_function")
    # obonet edges are child -> parent; is_a kept, part_of filtered out.
    g_nx.add_edge("GO:0002", "GO:0001", key="is_a")
    g_nx.add_edge("GO:0003", "GO:0001", key="part_of")

    g_gt, roots = convert_obo_to_gt_graph(g_nx, allowed_relations=["is_a"])
    assert g_gt.num_vertices() == 3
    assert g_gt.num_edges() == 1
    assert set(roots.keys()) == {"biological_process", "molecular_function"}

    _, bp_root = roots["biological_process"]
    sub = filter_graph_by_root(g_gt, bp_root)
    assert sub.num_vertices() == 2
    assert sub.num_edges() == 1


def test_build_graph_from_txt_and_json_and_upload() -> None:
    g_edge = build_graph_from_txt("3 0 1 1 2")
    assert g_edge is not None
    assert g_edge.num_vertices() == 3
    assert g_edge.num_edges() == 2

    g_adj = build_graph_from_txt("3 {1,2} {2} {}")
    assert g_adj is not None
    assert g_adj.num_vertices() == 3
    assert g_adj.num_edges() == 3

    graph_dict = {
        "name": "sample",
        "num_of_vertices": 2,
        "vertices": [
            {"index": 0, "N": [1], "pos": [0, 0], "name": "A", "extra": "x"},
            {"index": 1, "N": [], "pos": [1, 1], "name": "B"},
        ],
    }
    g_json = build_graph_from_json_contents(json.dumps(graph_dict))
    assert g_json.num_vertices() == 2
    assert g_json.vertex_properties["extra"][1] == EMPTY_PROPERTY_FIELD

    with pytest.raises(ValueError, match="Missing 'num_of_vertices'"):
        build_gt_graph_from_graph_dict({"vertices": []})

    class _FakeUpload:
        def __init__(self, filename: str, payload: bytes) -> None:
            self.filename = filename
            self._buf = io.BytesIO(payload)

        def read(self) -> bytes:
            return self._buf.read()

    g_loaded, root_id, godag, full_g, roots = load_graph_from_uploaded_file(
        _FakeUpload("g.json", json.dumps(graph_dict).encode("utf-8"))
    )
    assert g_loaded is not None and g_loaded.num_vertices() == 2
    assert (root_id, godag, full_g, roots) == (None, None, None, None)

    with pytest.raises(ValueError, match="Unsupported file type"):
        load_graph_from_uploaded_file(_FakeUpload("g.csv", b"a,b"))
