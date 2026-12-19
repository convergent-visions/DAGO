"""Regression tests for layout parameter calculation, presets, overrides, service."""

from __future__ import annotations

import logging
from types import SimpleNamespace

import grpc
import pytest
from conftest import make_graph
from layout.computation_backend_comms import (
    layout_params_to_proto,
    send_layout_computation_request_to_grpc_server,
)
from layout.overrides import apply_layout_overrides, validate_layout_overrides
from layout.params_builder import (
    build_layout_params,
    calculate_graph_size_score,
    calculate_layout_params,
    clamp,
    lerp,
)
from layout.presets import LAYOUT_PRESETS, apply_layout_preset
from layout.service import compute_layout


def test_clamp_and_lerp() -> None:
    assert clamp(-5.0, 0.0, 1.0) == 0.0
    assert clamp(0.4, 0.0, 1.0) == 0.4
    assert clamp(9.0, 0.0, 1.0) == 1.0
    assert lerp(2.0, 4.0, 0.0) == 2.0
    assert lerp(2.0, 4.0, 0.5) == 3.0
    assert lerp(2.0, 4.0, 1.0) == 4.0


def test_graph_size_score_bounds_and_monotonicity() -> None:
    s0 = calculate_graph_size_score(0)
    s100 = calculate_graph_size_score(100)
    s100k = calculate_graph_size_score(100_000)
    s1m = calculate_graph_size_score(1_000_000)
    assert s0 == 0.0
    assert 0.0 < s100 < s100k == 1.0
    assert s1m == 1.0


def test_presets_apply_expected_multipliers() -> None:
    base = calculate_layout_params(0.5)
    assert apply_layout_preset(base, None) == base
    assert apply_layout_preset(base, "unknown_category") == base

    bp = apply_layout_preset(base, "  Biological_Process ")
    expected = LAYOUT_PRESETS["biological_process"]
    assert bp.layout_drawer.box_width_coeff == pytest.approx(
        base.layout_drawer.box_width_coeff * expected["box_width_coeff"]
    )
    assert (
        bp.layout_drawer.min_required_distance_between_adjacent_levels
        == pytest.approx(
            base.layout_drawer.min_required_distance_between_adjacent_levels
            * expected["min_required_distance_between_adjacent_levels"]
        )
    )
    assert bp.layout_drawer.nested_colour_child_padding == pytest.approx(
        base.layout_drawer.nested_colour_child_padding
        * expected["nested_colour_child_padding"]
    )


def test_validate_and_apply_layout_overrides() -> None:
    assert validate_layout_overrides({}) == {}
    assert validate_layout_overrides({"box_width_coeff": 1}) == {"box_width_coeff": 1.0}

    with pytest.raises(ValueError, match="must be an object"):
        validate_layout_overrides(["box_width_coeff"])
    with pytest.raises(ValueError, match="Unsupported layout setting"):
        validate_layout_overrides({"unknown": 1.0})
    with pytest.raises(ValueError, match=r"between 0\.5 and 2\.0"):
        validate_layout_overrides({"box_width_coeff": True})
    with pytest.raises(ValueError, match=r"between 0\.5 and 2\.0"):
        validate_layout_overrides({"box_width_coeff": float("nan")})
    with pytest.raises(ValueError, match=r"between 0\.5 and 2\.0"):
        validate_layout_overrides({"box_width_coeff": 2.5})

    base = build_layout_params(500, category="molecular_function")
    updated = apply_layout_overrides(base, {"box_width_coeff": 1.5})
    assert updated.layout_drawer.box_width_coeff == pytest.approx(
        base.layout_drawer.box_width_coeff * 1.5
    )


def test_layout_params_to_proto_roundtrip() -> None:
    params = build_layout_params(250, category="cellular_component")
    proto = layout_params_to_proto(params)
    assert proto.graph_colourer.d_edges_threshold_coeff == 3
    assert proto.layout_drawer.box_width_coeff == pytest.approx(
        params.layout_drawer.box_width_coeff
    )


def test_send_layout_computation_request_to_grpc_server(
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    graph = make_graph()
    v0 = graph.add_vertex()
    v1 = graph.add_vertex()
    graph.add_edge(v0, v1)

    captured: dict[str, object] = {}

    class _FakeChannel:
        def __enter__(self):
            return self

        def __exit__(self, *_args):
            return False

    class _FakeStub:
        def __init__(self, _channel):
            pass

        def computeGraphLayout(self, edge_list, timeout):
            captured["edge_list"] = edge_list
            captured["timeout"] = timeout
            return SimpleNamespace(
                layoutPositions=[
                    SimpleNamespace(x=1.5, y=2.5),
                    SimpleNamespace(x=3.5, y=4.5),
                ]
            )

    monkeypatch.setattr(
        "layout.computation_backend_comms.grpc.insecure_channel",
        lambda addr: captured.setdefault("addr", addr) and _FakeChannel(),
    )
    monkeypatch.setattr(
        "layout.computation_backend_comms.py_to_cpp_backend_pb2_grpc.GraphLayoutServiceStub",
        _FakeStub,
    )

    params = build_layout_params(2)
    positions = send_layout_computation_request_to_grpc_server(
        graph,
        "cpp-backend",
        30311,
        logging.getLogger("test"),
        layout_params=params,
    )
    assert positions == [(1.5, 2.5), (3.5, 4.5)]
    assert captured["addr"] == "cpp-backend:30311"
    assert captured["timeout"] == 300.0
    edge_list = captured["edge_list"]
    assert edge_list.num_vertices == 2
    assert len(edge_list.edges) == 1
    assert (edge_list.edges[0].srcVertexIndex, edge_list.edges[0].destVertexIndex) == (
        0,
        1,
    )


def test_compute_layout_paths_and_fallback(monkeypatch: pytest.MonkeyPatch) -> None:
    logger = logging.getLogger("test")

    empty = make_graph()
    assert compute_layout(empty, "hierarchical", "h", 1, logger) == ([], False)

    graph = make_graph()
    v0 = graph.add_vertex()
    v1 = graph.add_vertex()
    graph.add_edge(v0, v1)

    radial_pos, radial_fallback = compute_layout(graph, "radial", "h", 1, logger)
    assert not radial_fallback
    assert len(radial_pos) == 2

    # Successful gRPC path
    monkeypatch.setattr(
        "layout.service.send_layout_computation_request_to_grpc_server",
        lambda *_a, **_kw: [(10.0, 20.0), (30.0, 40.0)],
    )
    pos, fallback = compute_layout(graph, "hierarchical", "h", 1, logger)
    assert not fallback
    assert pos == [(10.0, 20.0), (30.0, 40.0)]

    # Incomplete gRPC response triggers fallback
    monkeypatch.setattr(
        "layout.service.send_layout_computation_request_to_grpc_server",
        lambda *_a, **_kw: [(10.0, 20.0)],
    )
    pos, fallback = compute_layout(graph, "hierarchical", "h", 1, logger)
    assert fallback
    assert len(pos) == 2

    # gRPC RpcError triggers fallback
    def _raise_rpc(*_a, **_kw):
        raise grpc.RpcError("unavailable")

    monkeypatch.setattr(
        "layout.service.send_layout_computation_request_to_grpc_server",
        _raise_rpc,
    )
    pos, fallback = compute_layout(graph, "hierarchical", "h", 1, logger)
    assert fallback
    assert len(pos) == 2
