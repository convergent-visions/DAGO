"""Shared Flask request helpers and graph linearization utilities."""

from __future__ import annotations

import logging
from typing import Any

import graph_tool as gt
from flask import current_app
from graph_utils import EMPTY_PROPERTY_FIELD

__all__ = [
    "EMPTY_PROPERTY_FIELD",
    "build_response_json_string_for_make_graph_structure_req",
    "extract_vertex_names",
    "get_db_manager",
    "get_graph_storage",
    "get_layout_service_config",
    "get_logger",
    "linearize_graph_layout_and_links",
]


def get_graph_storage() -> Any:
    return current_app.config["GRAPH_STORAGE"]


def get_db_manager() -> Any:
    return current_app.config["DB_MANAGER"]


def get_logger() -> logging.Logger:
    return current_app.config["LOGGER"]


def get_layout_service_config() -> tuple[str, int]:
    return (
        current_app.config["LAYOUT_SERVICE_IP_ADDRESS"],
        current_app.config["LAYOUT_SERVICE_PORT"],
    )


def extract_vertex_names(G_gt: gt.Graph) -> list[str]:
    """Returns vertex display names, falling back to stringified vertex indices."""
    name_prop = G_gt.vertex_properties.get("name")
    if name_prop is None:
        return [str(int(v)) for v in G_gt.vertices()]
    return [str(name_prop[v]) for v in G_gt.vertices()]


def linearize_graph_layout_and_links(
    G_gt: gt.Graph, canvas_positions: list[tuple[float, float]]
) -> tuple[list[float], list[int]]:
    """Flattens ``(x, y)`` positions and directed edges into flat arrays for the UI."""
    linearized_positions: list[float] = []
    for x, y in canvas_positions:
        linearized_positions.append(x)
        linearized_positions.append(y)

    links: list[int] = []
    for edge in G_gt.edges():
        links.append(int(edge.source()))
        links.append(int(edge.target()))

    return linearized_positions, links


# Legacy alias kept for external callers.
build_response_json_string_for_make_graph_structure_req = (
    linearize_graph_layout_and_links
)
