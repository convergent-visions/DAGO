"""Graph lifecycle, layout recomputation, session, and persistence endpoints."""

from __future__ import annotations

import io
import json
from typing import Any

import graph_tool as gt
from flask import Blueprint, Response, jsonify, redirect, request, stream_with_context
from graph_utils import (
    build_gt_graph_from_graph_dict,
    filter_graph_by_root,
    load_graph_from_uploaded_file,
)
from layout.overrides import validate_layout_overrides
from layout.service import compute_layout
from routes.graph_data import (
    build_graph_from_graph_data,
    build_vertex_metadata_for_graph,
    extract_graph_config,
    linearized_layout_to_pairs,
    normalize_canvas_positions,
    serialize_vertex_properties,
)
from routes.helpers import (
    extract_vertex_names,
    get_db_manager,
    get_graph_storage,
    get_layout_service_config,
    get_logger,
    linearize_graph_layout_and_links,
)
from werkzeug.datastructures import FileStorage

graph_bp = Blueprint("graph", __name__)

_SUPPORTED_LAYOUT_TYPES = frozenset({"radial", "hierarchical"})
_SAVE_ADDITIONAL_CONFIG_KEYS = (
    "point_size",
    "space_size",
    "group_name",
    "favorites",
    "comments",
)
_ALLOWED_CONFIG_UPDATE_FIELDS = frozenset(
    {
        "favorites",
        "comments",
        "favorite_add",
        "favorite_remove",
        "comment_add",
        "comment_remove",
        "vertices",
        "name",
    }
)


def _progress_event(
    stage: str,
    message: str,
    data: dict[str, Any] | None = None,
) -> str:
    event: dict[str, Any] = {
        "stage": stage,
        "message": message,
    }
    if data is not None:
        event["data"] = data
    return json.dumps(event) + "\n"


def _parse_json_object_request() -> (
    tuple[dict[str, Any] | None, tuple[Any, int] | None]
):
    """Parses the request JSON body and ensures it is a JSON object."""
    try:
        data = request.get_json(force=True) or {}
    except Exception:
        return None, (jsonify({"error": "Invalid JSON"}), 400)

    if not isinstance(data, dict):
        return None, (jsonify({"error": "JSON body must be an object"}), 400)
    return data, None


def _is_valid_node_index(value: Any, num_vertices: int) -> bool:
    return (
        isinstance(value, int)
        and not isinstance(value, bool)
        and 0 <= value < num_vertices
    )


def _validate_save_graph_payload(data: Any, num_vertices: int) -> str | None:
    """Validates ``/save_graph`` request body; returns an error message or ``None``."""
    if (
        not isinstance(data, dict)
        or "canvas_positions" not in data
        or "links" not in data
    ):
        return "Canvas positions and links are required"

    # Omitted annotations remain unchanged; explicit empty lists clear them.
    for field in ("favorites", "comments"):
        if field in data and not isinstance(data[field], list):
            return f"{field} must be a list"

    if "favorites" in data and not all(
        _is_valid_node_index(index, num_vertices) for index in data["favorites"]
    ):
        return "favorites must contain valid node indices"

    if "comments" in data and not all(
        isinstance(comment, dict)
        and _is_valid_node_index(comment.get("nodeIndex"), num_vertices)
        for comment in data["comments"]
    ):
        return "comments must contain valid node references"

    if data.get("group_name") is not None and data.get("group_password") is None:
        return "Group password is required"

    return None


def _compute_and_format_layout(
    G_gt: gt.Graph,
    layout_type: str,
    *,
    category: str | None = None,
    layout_overrides: dict[str, float] | None = None,
) -> tuple[list[float], list[int], list[str], float, bool]:
    """Runs layout computation, normalization, linearization, and name extraction."""
    logger = get_logger()
    layout_host, layout_port = get_layout_service_config()

    canvas_positions, fallback_used = compute_layout(
        G_gt,
        layout_type,
        layout_host,
        layout_port,
        logger,
        category=category,
        layout_overrides=layout_overrides,
    )
    canvas_positions, space_size = normalize_canvas_positions(canvas_positions)
    transformed_positions, links = linearize_graph_layout_and_links(
        G_gt=G_gt, canvas_positions=canvas_positions
    )
    names = extract_vertex_names(G_gt)
    return transformed_positions, links, names, space_size, fallback_used


@graph_bp.route("/session_keepalive", methods=["POST"])
def session_keepalive():
    logger = get_logger()
    storage = get_graph_storage()

    logger.debug(request)
    data = request.get_json() or {}
    timestamp = data.get("date", "")
    graph_uuid = data.get("uuid")
    event_type = data.get("type", "nothing")
    if graph_uuid is not None:
        logger.info(f"Keepalive received for {graph_uuid}")
    storage.keepalive_message_queue.put((graph_uuid, timestamp, event_type))
    return jsonify({"status": "ok"}), 200


@graph_bp.route("/node/<string:graph_uuid>/<int:node_id>", methods=["GET"])
def get_node_information(graph_uuid: str, node_id: int):
    logger = get_logger()
    storage = get_graph_storage()

    logger.info(
        "Received call on endpoint /node/<graph_uuid=%s>/<node_id=%s>.",
        graph_uuid,
        node_id,
    )
    try:
        graph_info = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError as e:
        logger.error(f"Node data acquisition error: {e}")
        return jsonify({}), 404

    G_gt = graph_info["graph"]
    v = G_gt.vertex(node_id)
    metadata = serialize_vertex_properties(
        list(G_gt.vertex_properties.items()), v, parse_json_strings=True
    )

    logger.info(
        "Data returned on endpoint call /node/<graph_uuid=%s>/<node_id=%s>: %s",
        graph_uuid,
        node_id,
        metadata,
    )
    return jsonify(metadata), 200


@graph_bp.route("/node_index/<string:graph_uuid>/<string:node_name>", methods=["GET"])
def get_node_index(graph_uuid: str, node_name: str):
    """Returns the index of the node with the given name in the specified graph."""
    logger = get_logger()
    storage = get_graph_storage()

    logger.info(
        "Received call on endpoint /node_index/<graph_uuid=%s>/<node_name=%s>",
        graph_uuid,
        node_name,
    )

    try:
        graph_info = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError as e:
        logger.error(f"Node data acquisition error: {e}")
        return jsonify({}), 404

    G_gt: gt.Graph = graph_info["graph"]
    name_prop = G_gt.vertex_properties.get("name")

    if name_prop is None:
        return jsonify({"error": "Graph has no 'name' vertex property"}), 400

    target_name = node_name.lower()
    for v in G_gt.vertices():
        if str(name_prop[v]).lower() == target_name:
            return jsonify({"index": int(v)}), 200

    return jsonify({}), 404


@graph_bp.route("/flask_make_graph_structure", methods=["POST"])
def flask_make_graph_structure():
    file = request.files.get("file")

    if file is None or file.filename == "":
        return jsonify({"error": "No file provided"}), 400

    layout_type = request.form.get("layout_type", "hierarchical")
    root_namespace = request.form.get("root", None)

    logger = get_logger()
    storage = get_graph_storage()
    layout_host, layout_port = get_layout_service_config()

    filename = file.filename
    logger.info(
        "Received request on endpoint /flask_make_graph_structure for file "
        f"{filename} with layout_type={layout_type}"
    )

    file_contents = file.read()

    def generate():
        yield _progress_event("parsing", "Parsing graph file...")

        try:
            uploaded_file = FileStorage(
                stream=io.BytesIO(file_contents), filename=filename
            )
            G_gt, root_id, godag, full_graph, roots = load_graph_from_uploaded_file(
                uploaded_file, root_namespace=root_namespace
            )
        except ValueError as e:
            yield _progress_event("error", str(e))
            return
        except Exception as e:
            logger.error(f"Error while loading graph: {e}")
            yield _progress_event("error", "Failed to construct graph from file")
            return

        if G_gt is None:
            logger.error(f"Failed to create graph from file {filename}")
            yield _progress_event("error", "Failed to create graph")
            return

        logger.debug(
            f"Successfully extracted graph from {filename} "
            "and created a graph tool object based on it"
        )

        yield _progress_event("layout", "Computing graph layout...")
        canvas_positions, fallback_used = compute_layout(
            G_gt,
            layout_type,
            layout_host,
            layout_port,
            logger,
            category=root_namespace,
        )

        if fallback_used:
            yield _progress_event(
                "layout_fallback",
                "Radial layout computed because the hierarchical layout "
                "could not be computed.",
            )

        yield _progress_event("normalizing", "Normalizing graph positions...")
        canvas_positions, space_size = normalize_canvas_positions(canvas_positions)

        yield _progress_event("preparing", "Preparing graph data...")
        transformed_canvas_positions, links = linearize_graph_layout_and_links(
            G_gt=G_gt, canvas_positions=canvas_positions
        )
        names = extract_vertex_names(G_gt)

        logger.debug(
            f"Computed layout for {filename}, waiting for graph uuid generation..."
        )

        yield _progress_event("registering", "Registering graph session...")
        graph_uuid = storage.register_new_graph_data(
            {
                "name": filename,
                "graph": G_gt,
                "root_id": root_id,
                "godag": godag,
                "layout": transformed_canvas_positions,
                "space_size": int(space_size * 1.2),
                "full_graph": full_graph,
                "roots": roots,
                "current_category": root_namespace,
            }
        )
        yield _progress_event(
            "done",
            "Graph loaded successfully",
            {
                "uuid": graph_uuid,
                "canvas_positions": transformed_canvas_positions,
                "links": links,
                "names": names,
                "space_size": space_size,
                "categories": list(roots.keys()) if roots else None,
                "current_category": root_namespace,
            },
        )

    return Response(
        stream_with_context(generate()),
        mimetype="application/x-ndjson",
        headers={
            "Cache-Control": "no-cache",
            "X-Accel-Buffering": "no",
        },
    )


@graph_bp.route("/save_graph/<string:graph_uuid>", methods=["POST"])
def save_graph_to_db(graph_uuid: str):
    logger = get_logger()
    storage = get_graph_storage()
    db_manager = get_db_manager()

    logger.info(f"Received call on endpoint /save_graph/<graph_uuid={graph_uuid}>")
    try:
        graph_data = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError:
        return jsonify({"error": "Graph not found"}), 404

    name = graph_data["name"]
    G_gt = graph_data["graph"]

    data = request.get_json(force=True)
    validation_error = _validate_save_graph_payload(data, G_gt.num_vertices())
    if validation_error is not None:
        return jsonify({"error": validation_error}), 400

    graph_hash = data.get("graph_hash", "")
    group_name = data.get("group_name")
    group_password = data.get("group_password")

    # The group is what guards loading and deleting a graph, so it only gets
    # written when the caller proved it knows the group password.
    if group_name is not None and not db_manager.authorize_group(
        group_name, group_password
    ):
        return jsonify({"error": "Invalid group password"}), 403

    layout = linearized_layout_to_pairs(data["canvas_positions"])
    vertices_metadata = build_vertex_metadata_for_graph(G_gt)
    additional_config = {
        key: data[key] for key in _SAVE_ADDITIONAL_CONFIG_KEYS if key in data
    }
    adjacency_list = [
        list(G_gt.get_out_neighbors(i)) for i in range(G_gt.num_vertices())
    ]

    saved_hash = None
    if graph_hash:
        overridden = db_manager.override_existing_entry(
            graph_id=graph_hash,
            name=name,
            E_adj_list=adjacency_list,
            layout=layout,
            vertices_metadata=vertices_metadata,
            additional_config=additional_config,
        )
        # If the previous document was deleted in the meantime, insert as new.
        if overridden:
            saved_hash = graph_hash

    if saved_hash is None:
        saved_hash = db_manager.push_new_entry(
            name=name,
            E_adj_list=adjacency_list,
            layout=layout,
            vertices_metadata=vertices_metadata,
            additional_config=additional_config,
            permanent=group_name is not None,
        )

    if group_name is not None:
        db_manager.add_graph_to_group(saved_hash, group_name)

    expires_in_days = (
        db_manager.temporary_graph_ttl_days
        if group_name is None and db_manager.temporary_graph_ttl_days
        else None
    )
    return jsonify({"hash": saved_hash, "expires_in_days": expires_in_days}), 200


@graph_bp.route("/load_graph/<string:graph_hash>", methods=["GET"])
def load_graph_from_db(graph_hash: str):
    db_manager = get_db_manager()

    graph_data = db_manager.fetch_data(graph_hash)
    if graph_data is None:
        return jsonify({"error": "No graph with such hash kept in the database"}), 404

    built = build_graph_from_graph_data(graph_data)
    return jsonify({"graph_hash": graph_hash, **built}), 200


@graph_bp.route("/graph/<string:graph_hash>", methods=["DELETE"])
def delete_graph_from_db(graph_hash: str):
    logger = get_logger()
    db_manager = get_db_manager()

    logger.info(f"Received call on endpoint DELETE /graph/<graph_hash={graph_hash}>")

    data = request.get_json(silent=True) or {}
    group_name = data.get("group_name")
    group_password = data.get("group_password")

    if not group_name or not group_password:
        return jsonify({"error": "Group name and password are required"}), 400

    if not db_manager.is_valid_graph_id(graph_hash):
        return jsonify({"error": "Invalid graph hash"}), 400

    if not db_manager.verify_group_password(group_name, group_password):
        return jsonify({"error": "Invalid group or password"}), 403

    if not db_manager.delete_graph(graph_hash, group_name=group_name):
        return jsonify({"error": "No graph with such hash in this group"}), 404

    logger.info(f"Deleted graph {graph_hash} from group {group_name}")
    return jsonify({"deleted": graph_hash}), 200


@graph_bp.route("/g/<string:graph_hash>", methods=["GET"])
def redirect_to_front(graph_hash: str):
    frontend_url = request.host_url.rstrip("/")
    return redirect(f"{frontend_url}/?g={graph_hash}", code=302)


@graph_bp.route("/load_graph_from_json", methods=["POST"])
def load_graph_from_json():
    file = request.files.get("file")
    if file is None or file.filename == "":
        return jsonify({"error": "No file provided"}), 400

    layout_type = request.form.get("layout_type", "hierarchical")
    logger = get_logger()
    layout_host, layout_port = get_layout_service_config()

    try:
        graph_data = json.load(file)
    except Exception as e:
        return jsonify({"error": f"Failed to parse JSON: {e}"}), 400

    vertices = graph_data.get("vertices")
    num_vertices = graph_data.get("num_of_vertices")

    if not isinstance(vertices, list) or not isinstance(num_vertices, int):
        return (
            jsonify(
                {"error": "Invalid graph JSON: missing 'vertices' or 'num_of_vertices'"}
            ),
            400,
        )

    has_layout = all(
        isinstance(v.get("pos"), (list, tuple)) and len(v["pos"]) == 2 for v in vertices
    )
    if has_layout:
        built = build_graph_from_graph_data(graph_data)
        return jsonify({"graph_hash": None, **built}), 200

    G_gt = build_gt_graph_from_graph_dict(graph_data)
    canvas_positions, fallback_used = compute_layout(
        G_gt, layout_type, layout_host, layout_port, logger
    )
    linearized_canvas_positions, linearized_links = linearize_graph_layout_and_links(
        G_gt=G_gt, canvas_positions=canvas_positions
    )

    storage = get_graph_storage()
    graph_uuid = storage.register_new_graph_data(
        {
            "name": graph_data.get("name", file.filename or "graph_from_file"),
            "graph": G_gt,
            "root_id": None,
            "godag": None,
            "layout": linearized_canvas_positions,
        }
    )

    return (
        jsonify(
            {
                "graph_hash": None,
                "fallback_used": fallback_used,
                "uuid": graph_uuid,
                "canvas_positions": linearized_canvas_positions,
                "links": linearized_links,
                "config": extract_graph_config(graph_data),
                "names": extract_vertex_names(G_gt),
            }
        ),
        200,
    )


@graph_bp.route("/recompute_layout/<string:graph_uuid>", methods=["POST"])
def recompute_layout(graph_uuid: str):
    storage = get_graph_storage()

    try:
        graph_data = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError:
        return jsonify({"error": "Graph not found"}), 404

    data, error_response = _parse_json_object_request()
    if error_response is not None:
        return error_response
    assert data is not None

    try:
        layout_overrides = validate_layout_overrides(
            data.get("layout_overrides", graph_data.get("layout_overrides", {}))
        )
    except ValueError as e:
        return jsonify({"error": str(e)}), 400

    layout_type = data.get("layout_type", "hierarchical")
    if layout_type not in _SUPPORTED_LAYOUT_TYPES:
        return jsonify({"error": "Unsupported layout_type"}), 400

    G_gt = graph_data.get("graph")
    if G_gt is None:
        return jsonify({"error": "Graph not available in session"}), 500

    (
        transformed_canvas_positions,
        links,
        names,
        space_size,
        fallback_used,
    ) = _compute_and_format_layout(
        G_gt,
        layout_type,
        category=graph_data.get("current_category"),
        layout_overrides=layout_overrides,
    )

    graph_data["layout_overrides"] = layout_overrides
    graph_data["layout"] = transformed_canvas_positions
    graph_data["space_size"] = int(space_size * 1.2)

    return (
        jsonify(
            {
                "uuid": graph_uuid,
                "canvas_positions": transformed_canvas_positions,
                "links": links,
                "names": names,
                "space_size": space_size,
                "fallback_used": fallback_used,
                "layout_overrides": layout_overrides,
            }
        ),
        200,
    )


@graph_bp.route("/change_category/<string:graph_uuid>", methods=["POST"])
def change_category(graph_uuid: str):
    storage = get_graph_storage()

    try:
        graph_data = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError:
        return jsonify({"error": "Graph not found"}), 404

    data, error_response = _parse_json_object_request()
    if error_response is not None:
        return error_response
    assert data is not None

    try:
        previous_overrides = (
            graph_data.get("layout_overrides", {})
            if data.get("category") == graph_data.get("current_category")
            else {}
        )
        layout_overrides = validate_layout_overrides(
            data.get("layout_overrides", previous_overrides)
        )
    except ValueError as e:
        return jsonify({"error": str(e)}), 400

    category = data.get("category")
    if not category:
        return jsonify({"error": "Missing 'category'"}), 400

    layout_type = data.get("layout_type", "hierarchical")
    if layout_type not in _SUPPORTED_LAYOUT_TYPES:
        return jsonify({"error": "Unsupported layout_type"}), 400

    full_graph = graph_data.get("full_graph")
    roots = graph_data.get("roots")
    if full_graph is None or not roots:
        return jsonify({"error": "This graph does not support changing category"}), 400

    root_id, root_vertex = roots.get(category, (None, None))
    if root_vertex is None:
        return jsonify({"error": f"Unknown category '{category}'"}), 400

    G_gt = filter_graph_by_root(full_graph, root_vertex)
    (
        transformed_canvas_positions,
        links,
        names,
        space_size,
        fallback_used,
    ) = _compute_and_format_layout(
        G_gt,
        layout_type,
        category=category,
        layout_overrides=layout_overrides,
    )

    graph_data["graph"] = G_gt
    graph_data["root_id"] = root_id
    graph_data["layout"] = transformed_canvas_positions
    graph_data["space_size"] = int(space_size * 1.2)
    graph_data["current_category"] = category
    graph_data["layout_overrides"] = layout_overrides

    return (
        jsonify(
            {
                "uuid": graph_uuid,
                "canvas_positions": transformed_canvas_positions,
                "links": links,
                "names": names,
                "space_size": space_size,
                "fallback_used": fallback_used,
                "category": category,
                "layout_overrides": layout_overrides,
            }
        ),
        200,
    )


@graph_bp.route("/update_graph_config/<string:graph_hash>", methods=["POST"])
def update_graph_config(graph_hash: str):
    logger = get_logger()
    db_manager = get_db_manager()

    logger.info(
        f"Received call on endpoint /update_graph_config/<graph_hash={graph_hash}>"
    )

    try:
        data = request.get_json(force=True) or {}
    except Exception:
        return jsonify({"error": "Invalid JSON"}), 400

    new_vals = {k: v for k, v in data.items() if k in _ALLOWED_CONFIG_UPDATE_FIELDS}
    if not new_vals:
        return jsonify({"error": "No allowed fields in payload"}), 400

    if not db_manager.is_valid_graph_id(graph_hash):
        return jsonify({"error": "Invalid graph hash"}), 400

    try:
        updated = db_manager.update_existing_entry(graph_hash, new_vals)
    except ValueError as e:
        return jsonify({"error": str(e)}), 400
    except Exception as e:
        logger.exception("Failed to update graph config")
        return jsonify({"error": str(e)}), 500

    if not updated:
        return jsonify({"error": "No graph with such hash kept in the database"}), 404

    return jsonify({"status": "ok"}), 200
