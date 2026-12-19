"""Radial DAG layout algorithm used directly and as fallback for hierarchical layout."""

from __future__ import annotations

import logging
from numbers import Number
from typing import Any

import graph_tool as gt
import graph_tool.topology as gt_top
import numpy as np

logger = logging.getLogger(__name__)

MinDistsEntry = tuple[Number, Any]

INFINITY = 2_147_483_647
PI = np.pi
RADIUS = 10


def find_roots(G: gt.Graph) -> list[gt.Vertex]:
    """Returns all vertices with in-degree zero."""
    return [v for v in G.vertices() if v.in_degree() == 0]


def update_min_dists(current: np.ndarray, newly_found: np.ndarray) -> np.ndarray:
    """Element-wise min distance merge; ties overwrite (``<`` keeps current)."""
    current_arr = np.asarray(current)
    newly_found_arr = np.asarray(newly_found)
    keep_current = current_arr[:, 0] < newly_found_arr[:, 0]
    return np.where(keep_current[:, np.newaxis], current_arr, newly_found_arr)


def _property_map_to_1d_array(prop_map: Any) -> np.ndarray:
    """Extracts a 1D NumPy view from a graph-tool VertexPropertyMap or iterable."""
    raw = getattr(prop_map, "a", None)
    if raw is not None:
        return np.asarray(raw)
    return np.asarray(list(prop_map))


def build_newly_found(
    dist_map: gt.VertexPropertyMap, pred_map: gt.VertexPropertyMap
) -> np.ndarray:
    """Combines distance and predecessor property maps into an ``(n, 2)`` array."""
    dists = _property_map_to_1d_array(dist_map)
    preds = _property_map_to_1d_array(pred_map)
    return np.column_stack((dists, preds))


def compute_min_distances_after_finding_roots(
    G: gt.Graph, roots: list[gt.Vertex]
) -> np.ndarray:
    """Computes shortest-path distances and predecessors from every root."""
    n = G.num_vertices()
    min_dists = np.empty((n, 2), dtype=object)
    min_dists[:, 0] = INFINITY
    min_dists[:, 1] = None

    pred_map = G.vertex_index.copy()
    logger.debug("Preparing to compute min distances from %d root(s)", len(roots))
    for root in roots:
        min_dists_for_root, pred_map = gt_top.shortest_distance(
            G, source=root, directed=True, pred_map=pred_map
        )
        min_dists = update_min_dists(
            current=min_dists,
            newly_found=build_newly_found(min_dists_for_root, pred_map),
        )

    return min_dists


def compute_min_distances(G: gt.Graph) -> np.ndarray:
    return compute_min_distances_after_finding_roots(G, find_roots(G))


def fix_for_vertices_with_inf_distance(
    G: gt.Graph, min_distances: np.ndarray | list[tuple[int, int]]
) -> np.ndarray:
    """Assigns distances to vertices unreachable from any root (e.g. cycles)."""
    min_dists_arr = np.asarray(min_distances, dtype=object)
    pred_map = G.vertex_index.copy()
    for i in range(len(min_dists_arr)):
        if min_dists_arr[i, 0] == INFINITY:
            min_dists_for_root, pred_map = gt_top.shortest_distance(
                G, source=i, directed=True, pred_map=pred_map
            )
            min_dists_arr = update_min_dists(
                current=min_dists_arr,
                newly_found=build_newly_found(
                    dist_map=min_dists_for_root, pred_map=pred_map
                ),
            )

    return min_dists_arr


def _place_root_level(
    sorted_entries: list[tuple[Any, Any, int]],
    count: int,
    radius: float,
    canvas_positions: list[tuple[Number, Number]],
    valid_degree_ranges: list[tuple[Number, Number]],
) -> float:
    """Places distance-0 roots and returns the radius to use for the next ring."""
    if count == 1:
        _, _, index = sorted_entries[0]
        valid_degree_ranges[index] = (0, 2 * PI)
        canvas_positions[index] = (0, 0)
        return 0

    step = (2 * PI) / count
    for j in range(count):
        _, _, index = sorted_entries[j]
        angle = j * step
        canvas_positions[index] = (radius * np.cos(angle), radius * np.sin(angle))
        valid_degree_ranges[index] = (angle - step / 2, angle + step / 2)
    return radius


def _child_angle_range(
    low: float, high: float, order: int, sibling_count: int
) -> tuple[float, float]:
    """Divides a parent's angular sector among its ``sibling_count`` children."""
    if order == sibling_count and order == 1:
        return (low, high)
    if order == sibling_count:
        return (
            low + (2 * order - 1) * (high - low) / (2 * (sibling_count + 1)),
            high,
        )
    if order == 1:
        return (
            low,
            low + (2 * order + 1) * (high - low) / (2 * (sibling_count + 1)),
        )
    phi = (high - low) / (2 * (sibling_count + 1))
    return (low + (2 * order - 1) * phi, low + (2 * order + 1) * phi)


def _place_descendant_level(
    sorted_entries: list[tuple[Any, Any, int]],
    start: int,
    end: int,
    radius: float,
    canvas_positions: list[tuple[Number, Number]],
    valid_degree_ranges: list[tuple[Number, Number]],
    number_of_children: list[int],
    remaining_children: list[int],
) -> None:
    """Places all vertices at a non-zero distance ring within their parents' sectors."""
    for j in range(start, end):
        _, pred, _ = sorted_entries[j]
        number_of_children[pred] += 1
        remaining_children[pred] += 1

    for j in range(start, end):
        _, pred, index = sorted_entries[j]
        order = remaining_children[pred]
        sibling_count = number_of_children[pred]
        low, high = valid_degree_ranges[pred]

        degree = low + order * (high - low) / (sibling_count + 1)
        canvas_positions[index] = (radius * np.cos(degree), radius * np.sin(degree))
        valid_degree_ranges[index] = _child_angle_range(low, high, order, sibling_count)
        remaining_children[pred] -= 1


def make_graph_structure(G: gt.Graph) -> list[tuple[Number, Number]]:
    """Computes radial ``(x, y)`` coordinates for all vertices in ``G``."""
    min_distances_arr = compute_min_distances_after_finding_roots(G, find_roots(G))
    min_distances_arr = fix_for_vertices_with_inf_distance(G, min_distances_arr)
    logger.debug("Computed min distances for %d vertices", len(min_distances_arr))

    n = len(min_distances_arr)
    sorted_entries: list[tuple[Any, Any, int]] = [
        (min_distances_arr[i, 0], min_distances_arr[i, 1], i) for i in range(n)
    ]
    sorted_entries.sort(key=lambda entry: entry[0])

    canvas_positions: list[tuple[Number, Number]] = [(0, 0)] * n
    valid_degree_ranges: list[tuple[Number, Number]] = [(0, 0)] * n
    number_of_children = [0] * n
    remaining_children = [0] * n

    radius: float = RADIUS
    i = 0
    while i < n:
        dist = sorted_entries[i][0]
        j = i
        while j < n and sorted_entries[j][0] == dist:
            j += 1

        if dist == 0:
            radius = _place_root_level(
                sorted_entries, j, radius, canvas_positions, valid_degree_ranges
            )
        else:
            _place_descendant_level(
                sorted_entries,
                i,
                j,
                radius,
                canvas_positions,
                valid_degree_ranges,
                number_of_children,
                remaining_children,
            )

        i = j
        radius += RADIUS

    if not canvas_positions:
        return []

    min_x = abs(min(x for x, _ in canvas_positions))
    min_y = abs(min(y for _, y in canvas_positions))
    return [(x + min_x, y + min_y) for x, y in canvas_positions]
