"""Graph JSON export endpoint."""

from __future__ import annotations

from datetime import datetime, timezone
from typing import Any

import graph_tool as gt
from flask import Blueprint, jsonify
from routes.graph_data import linearized_layout_to_pairs, serialize_vertex_properties
from routes.helpers import get_graph_storage

export_bp = Blueprint("export", __name__)


@export_bp.route("/export_graph/<string:graph_uuid>", methods=["GET"])
def export_graph(graph_uuid: str):
    storage = get_graph_storage()

    try:
        graph_info = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError:
        return jsonify({"error": "Graph not found"}), 404

    G_gt: gt.Graph = graph_info["graph"]
    name: str = graph_info.get("name", f"graph_{graph_uuid}")
    layout_linearized = graph_info.get("layout")

    n = G_gt.num_vertices()
    if layout_linearized is not None and len(layout_linearized) == 2 * n:
        positions = linearized_layout_to_pairs(layout_linearized)
    else:
        positions = [(0.0, 0.0)] * n

    prop_items = list(G_gt.vertex_properties.items())
    vertices: list[dict[str, Any]] = [
        {
            "index": i,
            "N": [int(w) for w in G_gt.get_out_neighbors(v)],
            "pos": [positions[i][0], positions[i][1]],
            **serialize_vertex_properties(prop_items, v),
        }
        for i, v in enumerate(G_gt.vertices())
    ]

    export_payload: dict[str, Any] = {
        "name": name,
        "num_of_vertices": int(n),
        "last_entry_update": datetime.now(timezone.utc)
        .replace(tzinfo=None)
        .isoformat(),
        "vertices": vertices,
        "point_size": graph_info.get("point_size", 1),
        "space_size": graph_info.get("space_size", 256),
    }

    return jsonify(export_payload), 200
