"""Graph payload serialization, normalization, and session hydration helpers."""

from __future__ import annotations

import json
from collections.abc import Sequence
from typing import Any

import graph_tool as gt
from graph_utils import (
    EMPTY_PROPERTY_FIELD,
    build_gt_graph_from_graph_dict,
    convert_to_json_parsable_representation,
)
from routes.helpers import extract_vertex_names, get_graph_storage

GRAPH_CONFIG_EXCLUDE_KEYS = frozenset(
    {
        "name",
        "num_of_vertices",
        "last_entry_update",
        "vertices",
        "_id",
    }
)

_MAX_CANVAS_EXTENT = 8192


def extract_graph_config(graph_data: dict[str, Any]) -> dict[str, Any]:
    """Returns non-structural configuration fields stored alongside a graph."""
    return {
        key: value
        for key, value in graph_data.items()
        if key not in GRAPH_CONFIG_EXCLUDE_KEYS
    }


def normalize_canvas_positions(
    canvas_positions: list[tuple[float, float]],
) -> tuple[list[tuple[float, float]], float]:
    """Scales coordinates into ``[-8192, 8192]`` per axis and returns ``space_size``."""
    space_size = 0.0
    max_abs_x = float("-inf")
    max_abs_y = float("-inf")

    for x, y in canvas_positions:
        abs_x = abs(x)
        abs_y = abs(y)
        if abs_x > max_abs_x:
            max_abs_x = abs_x
        if abs_y > max_abs_y:
            max_abs_y = abs_y
        if abs_x > space_size:
            space_size = abs_x
        if abs_y > space_size:
            space_size = abs_y

    coeff_x = _MAX_CANVAS_EXTENT / max_abs_x if max_abs_x > _MAX_CANVAS_EXTENT else 1
    coeff_y = _MAX_CANVAS_EXTENT / max_abs_y if max_abs_y > _MAX_CANVAS_EXTENT else 1
    scaled_canvas_positions = [(x * coeff_x, y * coeff_y) for x, y in canvas_positions]

    return scaled_canvas_positions, space_size


def linearized_layout_to_pairs(
    linearized_layout: Sequence[float],
) -> list[tuple[float, float]]:
    """Groups a flat ``[x0, y0, x1, y1, ...]`` layout list into ``(x, y)`` pairs."""
    return [
        (linearized_layout[2 * i], linearized_layout[2 * i + 1])
        for i in range(len(linearized_layout) // 2)
    ]


def serialize_vertex_properties(
    prop_items: Sequence[tuple[str, Any]],
    vertex: Any,
    *,
    parse_json_strings: bool = False,
) -> dict[str, Any]:
    """Extracts JSON-safe properties for one vertex, skipping sentinel values."""
    result: dict[str, Any] = {}
    for prop_name, prop_map in prop_items:
        val = prop_map[vertex]
        if val == EMPTY_PROPERTY_FIELD:
            continue
        if parse_json_strings:
            try:
                result[prop_name] = json.loads(val)
                continue
            except (json.JSONDecodeError, TypeError):
                pass
        result[prop_name] = convert_to_json_parsable_representation(val)
    return result


def build_vertex_metadata_for_graph(G_gt: gt.Graph) -> list[dict[str, Any]]:
    """Builds per-vertex metadata dicts for every vertex in ``G_gt``."""
    prop_items = list(G_gt.vertex_properties.items())
    return [
        serialize_vertex_properties(prop_items, vertex) for vertex in G_gt.vertices()
    ]


def build_linearized_links_and_positions(
    graph_data: dict[str, Any],
) -> tuple[list[int], list[float]]:
    """Extracts flat link and position arrays from a stored/exported graph dict."""
    n = graph_data["num_of_vertices"]
    vertices_data = graph_data["vertices"]

    linearized_links: list[int] = []
    linearized_canvas_positions: list[float] = [0.0] * (2 * n)
    for vertex_index in range(n):
        vertex_entry = vertices_data[vertex_index]
        for neighbor in vertex_entry["N"]:
            linearized_links.extend((vertex_index, neighbor))
        x, y = vertex_entry["pos"]
        linearized_canvas_positions[2 * vertex_index] = x
        linearized_canvas_positions[2 * vertex_index + 1] = y

    return linearized_links, linearized_canvas_positions


def build_graph_from_graph_data(graph_data: dict[str, Any]) -> dict[str, Any]:
    """Hydrates a stored/JSON graph into a session and returns the API payload."""
    G_gt = build_gt_graph_from_graph_dict(graph_data)
    (
        linearized_links,
        linearized_canvas_positions,
    ) = build_linearized_links_and_positions(graph_data)

    payload = {
        "name": graph_data["name"],
        "graph": G_gt,
        "root_id": None,
        "godag": None,
        "layout": linearized_canvas_positions,
        "point_size": graph_data.get("point_size", 1),
        "space_size": graph_data.get("space_size", 256),
    }

    graph_uuid = get_graph_storage().register_new_graph_data(payload)

    return {
        "uuid": graph_uuid,
        "canvas_positions": linearized_canvas_positions,
        "links": linearized_links,
        "config": extract_graph_config(graph_data),
        "names": extract_vertex_names(G_gt),
    }
