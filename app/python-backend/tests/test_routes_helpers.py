"""Regression tests for route helpers, graph serialization, search, and validation."""

from __future__ import annotations

import json

import pytest
from conftest import make_graph
from graph_utils import EMPTY_PROPERTY_FIELD
from routes.graph import _progress_event, _validate_save_graph_payload
from routes.graph_data import (
    build_linearized_links_and_positions,
    build_vertex_metadata_for_graph,
    extract_graph_config,
    linearized_layout_to_pairs,
    normalize_canvas_positions,
    serialize_vertex_properties,
)
from routes.helpers import (
    build_response_json_string_for_make_graph_structure_req,
    extract_vertex_names,
    linearize_graph_layout_and_links,
)
from routes.search import _parse_search_filters, _value_matches


def test_normalize_canvas_positions_scaling_and_noop() -> None:
    small = [(10.0, -20.0), (50.0, 100.0)]
    scaled, space = normalize_canvas_positions(small)
    assert scaled == small
    assert space == 100.0

    large = [(16384.0, -4096.0), (-8192.0, 24576.0)]
    scaled_large, space_large = normalize_canvas_positions(large)
    assert space_large == 24576.0
    assert scaled_large[0][0] == pytest.approx(8192.0)
    assert scaled_large[1][1] == pytest.approx(8192.0)
    assert scaled_large[0][1] == pytest.approx(-4096.0 * (8192 / 24576.0))


def test_linearize_and_pair_roundtrip() -> None:
    assert (
        build_response_json_string_for_make_graph_structure_req
        is linearize_graph_layout_and_links
    )
    g = make_graph()
    v0 = g.add_vertex()
    v1 = g.add_vertex()
    g.add_edge(v0, v1)

    pos = [(1.5, 2.5), (3.5, 4.5)]
    flat_pos, links = linearize_graph_layout_and_links(g, pos)
    assert flat_pos == [1.5, 2.5, 3.5, 4.5]
    assert links == [0, 1]
    assert linearized_layout_to_pairs(flat_pos) == pos
    assert extract_vertex_names(g) == ["0", "1"]


def test_vertex_property_serialization_and_graph_dict_helpers() -> None:
    g = make_graph()
    v0 = g.add_vertex()
    v1 = g.add_vertex()
    g.add_edge(v0, v1)

    name_prop = g.new_vertex_property("string")
    name_prop[v0] = "alpha"
    name_prop[v1] = "beta"
    tag_prop = g.new_vertex_property("object")
    tag_prop[v0] = '["a", "b"]'
    tag_prop[v1] = EMPTY_PROPERTY_FIELD
    g.vertex_properties["name"] = name_prop
    g.vertex_properties["tags"] = tag_prop

    meta = build_vertex_metadata_for_graph(g)
    assert meta == [{"name": "alpha", "tags": '["a", "b"]'}, {"name": "beta"}]

    parsed = serialize_vertex_properties(
        list(g.vertex_properties.items()), v0, parse_json_strings=True
    )
    assert parsed == {"name": "alpha", "tags": ["a", "b"]}

    graph_dict = {
        "_id": "abc",
        "name": "g",
        "num_of_vertices": 2,
        "last_entry_update": "now",
        "point_size": 2,
        "favorites": [0],
        "vertices": [
            {"index": 0, "N": [1], "pos": [1.0, 2.0]},
            {"index": 1, "N": [], "pos": [3.0, 4.0]},
        ],
    }
    assert extract_graph_config(graph_dict) == {"point_size": 2, "favorites": [0]}
    links, flat_pos = build_linearized_links_and_positions(graph_dict)
    assert links == [0, 1]
    assert flat_pos == [1.0, 2.0, 3.0, 4.0]


def test_search_filter_parsing_and_value_matching() -> None:
    assert (
        _parse_search_filters([{"field": " name ", "query": "  "}], match_case=False)
        is None
    )
    assert _parse_search_filters(
        [{"field": " name ", "query": " Cell "}], match_case=False
    ) == [("name", "cell")]
    assert _parse_search_filters([{"field": "", "query": "Cell"}], match_case=True) == [
        ("", "Cell")
    ]

    assert _value_matches("Cell division", "cell", match_case=False, match_words=True)
    assert not _value_matches(
        "Cellular process", "cell", match_case=False, match_words=True
    )
    assert _value_matches(
        "Cellular process", "cell", match_case=False, match_words=False
    )
    assert not _value_matches(
        "Cell division", "cell", match_case=True, match_words=False
    )
    assert _value_matches(
        ["foo", "bar_baz"], "bar_baz", match_case=False, match_words=True
    )
    assert not _value_matches(None, "x", match_case=False, match_words=False)


def test_save_payload_validation_and_progress_event() -> None:
    event = json.loads(_progress_event("done", "ok", {"uuid": "u1"}))
    assert event == {"stage": "done", "message": "ok", "data": {"uuid": "u1"}}

    valid = {"canvas_positions": [0, 0, 1, 1], "links": [0, 1]}
    assert _validate_save_graph_payload(valid, 2) is None
    assert _validate_save_graph_payload({"links": []}, 2) == (
        "Canvas positions and links are required"
    )
    assert _validate_save_graph_payload({**valid, "favorites": "bad"}, 2) == (
        "favorites must be a list"
    )
    assert _validate_save_graph_payload({**valid, "favorites": [True]}, 2) == (
        "favorites must contain valid node indices"
    )
    assert _validate_save_graph_payload({**valid, "favorites": [2]}, 2) == (
        "favorites must contain valid node indices"
    )
    assert (
        _validate_save_graph_payload({**valid, "comments": [{"nodeIndex": 5}]}, 2)
        == "comments must contain valid node references"
    )
    assert _validate_save_graph_payload({**valid, "group_name": "bio"}, 2) == (
        "Group password is required"
    )
