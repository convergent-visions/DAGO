"""Metadata search endpoint for active graph sessions."""

from __future__ import annotations

import re
from typing import Any

import graph_tool as gt
from flask import Blueprint, jsonify, request
from routes.graph_data import serialize_vertex_properties
from routes.helpers import get_graph_storage, get_logger

search_bp = Blueprint("search", __name__)

_NON_WORD_RE = re.compile(r"\W+")


def _value_matches(
    value: Any,
    normalized_query: str,
    *,
    match_case: bool,
    match_words: bool,
) -> bool:
    """Returns whether ``value`` (scalar or collection) matches ``normalized_query``."""
    if value is None:
        return False

    if isinstance(value, (list, tuple, set)):
        return any(
            _value_matches(
                item,
                normalized_query,
                match_case=match_case,
                match_words=match_words,
            )
            for item in value
        )

    value_text = str(value)
    value_normalized = value_text if match_case else value_text.lower()

    if match_words:
        return normalized_query in (
            token for token in _NON_WORD_RE.split(value_normalized) if token
        )

    return normalized_query in value_normalized


def _parse_search_filters(
    raw_filters: list[dict[str, Any]], *, match_case: bool
) -> list[tuple[str, str]] | None:
    """Cleans and normalizes search filters; returns ``None`` if any query is empty."""
    cleaned: list[tuple[str, str]] = []
    for raw_filter in raw_filters:
        field = (raw_filter.get("field") or "").strip()
        query = str(raw_filter.get("query") or "").strip()
        if not query:
            return None
        normalized_query = query if match_case else query.lower()
        cleaned.append((field, normalized_query))
    return cleaned


@search_bp.route("/search_node/<string:graph_uuid>", methods=["POST"])
def search_node(graph_uuid: str):
    """Searches vertices matching all supplied metadata filters.

    Expected JSON payload::

        {
          "filters": [{"field": "name" | "" | "<vertex_prop>", "query": "<text>"}],
          "matchCase": bool,
          "matchWords": bool
        }
    """
    logger = get_logger()
    storage = get_graph_storage()

    logger.info(f"Received call on endpoint /search_node/<graph_uuid={graph_uuid}>")

    try:
        graph_data = storage.get_graph_data_for_id(graph_uuid)
    except RuntimeError:
        return jsonify({"error": "Graph not found"}), 404

    G_gt: gt.Graph = graph_data["graph"]
    all_props = G_gt.vertex_properties

    data = request.get_json(force=True)
    filters = data.get("filters")
    match_case = bool(data.get("matchCase", False))
    match_words = bool(data.get("matchWords", False))

    cleaned_filters = _parse_search_filters(filters, match_case=match_case)
    if cleaned_filters is None:
        return jsonify({"error": "Empty query in filters"}), 400

    prop_items = list(all_props.items())
    prop_values = [prop for _, prop in prop_items]
    results: list[dict[str, Any]] = []

    for v in G_gt.vertices():
        matches_all = True
        for field, normalized_query in cleaned_filters:
            if field == "":
                matched_this = any(
                    _value_matches(
                        prop[v],
                        normalized_query,
                        match_case=match_case,
                        match_words=match_words,
                    )
                    for prop in prop_values
                )
            else:
                if field not in all_props:
                    return jsonify({"error": f"Invalid field: {field}"}), 400
                matched_this = _value_matches(
                    all_props[field][v],
                    normalized_query,
                    match_case=match_case,
                    match_words=match_words,
                )

            if not matched_this:
                matches_all = False
                break

        if not matches_all:
            continue

        node_entry: dict[str, Any] = {
            "index": int(v),
            **serialize_vertex_properties(prop_items, v, parse_json_strings=True),
        }
        results.append(node_entry)

    if not results:
        return jsonify({"error": "No matching nodes found"}), 404

    logger.info(f"Successful node search for graph with uuid as follows: {graph_uuid}")
    return jsonify(results), 200
