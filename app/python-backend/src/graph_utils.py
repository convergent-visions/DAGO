"""Graph loading, parsing, filtering, and value conversion helpers."""

from __future__ import annotations

import io
import json
import tempfile
from typing import Any

import graph_tool as gt
import networkx as nx
import numpy as np
import obonet
from goatools.obo_parser import GODag

EMPTY_PROPERTY_FIELD = "$N/A$"
_RESERVED_VERTEX_FIELDS = frozenset({"index", "N", "pos"})


def convert_to_json_parsable_representation(gt_value: Any) -> Any:
    """Converts graph-tool / NumPy scalar and vector values into JSON-safe types."""
    if isinstance(gt_value, str):
        return gt_value
    if isinstance(gt_value, np.integer):
        return int(gt_value)
    if isinstance(gt_value, np.floating):
        return float(gt_value)
    if "Vector" in type(gt_value).__name__:
        return list(gt_value)
    return gt_value


def convert_obo_to_gt_graph(
    G_nx: nx.MultiDiGraph,
    allowed_relations: list[str] | None = None,
) -> tuple[gt.Graph, dict[str, tuple[str, gt.Vertex]]]:
    """Converts a NetworkX MultiDiGraph (from obonet) into a graph-tool Graph."""
    G_gt = gt.Graph(directed=True)
    vertex_mapping: dict[str, gt.Vertex] = {}
    roots: dict[str, tuple[str, gt.Vertex]] = {}

    id_prop = G_gt.new_vertex_property("string")
    name_prop = G_gt.new_vertex_property("string")
    namespace_prop = G_gt.new_vertex_property("string")
    def_prop = G_gt.new_vertex_property("string")
    synonym_prop = G_gt.new_vertex_property("vector<string>")
    isa_prop = G_gt.new_vertex_property("vector<string>")

    allowed_set = set(allowed_relations) if allowed_relations is not None else None

    for node in G_nx.nodes():
        v = G_gt.add_vertex()
        data = G_nx.nodes[node]
        id_prop[v] = node
        name_prop[v] = data.get("name", "")
        namespace_prop[v] = data.get("namespace", "")
        def_prop[v] = data.get("def", "")
        synonym_prop[v] = data.get("synonym", [])
        isa_prop[v] = data.get("is_a", [])
        vertex_mapping[node] = v

    for source, dest, key in G_nx.edges(keys=True):
        if allowed_set is not None and key not in allowed_set:
            continue
        # obonet edges point from child to parent; reverse them to parent -> child.
        G_gt.add_edge(vertex_mapping[dest], vertex_mapping[source])

    G_gt.vertex_properties["id"] = id_prop
    G_gt.vertex_properties["name"] = name_prop
    G_gt.vertex_properties["namespace"] = namespace_prop
    G_gt.vertex_properties["def"] = def_prop
    G_gt.vertex_properties["synonym"] = synonym_prop
    G_gt.vertex_properties["is_a"] = isa_prop

    for v in G_gt.vertices():
        if v.in_degree() == 0:
            namespace = namespace_prop[v].lower()
            roots[namespace] = (id_prop[v], v)

    return G_gt, roots


# Preserve the legacy misspelled symbol for external callers.
convert_obo_to_gt_grah = convert_obo_to_gt_graph


def build_gt_graph_from_obo(
    obo_file_contents: str,
) -> tuple[gt.Graph, dict[str, tuple[str, gt.Vertex]], GODag]:
    """Builds a graph-tool Graph, namespace root map, and GODag from OBO text."""
    obo_file_wrapper = io.StringIO(obo_file_contents)
    with tempfile.NamedTemporaryFile(suffix=".obo", mode="w") as tmp:
        tmp.write(obo_file_contents)
        tmp.flush()
        godag = GODag(tmp.name)

    G_gt, roots = convert_obo_to_gt_graph(
        obonet.read_obo(obo_file_wrapper), allowed_relations=["is_a"]
    )
    return G_gt, roots, godag


def build_graph_from_txt(txt_file_contents: str) -> gt.Graph | None:
    """Parses a plain-text adjacency-list or edge-list graph representation."""
    elems = txt_file_contents.split()
    if not elems:
        return gt.Graph(directed=True)

    n = int(elems[0])
    G_gt = gt.Graph(directed=True)
    vertices = [G_gt.add_vertex() for _ in range(n)]

    # NOTE: Pre-existing behaviour returns None for a vertex-only txt file.
    if len(elems) == 1:
        return None

    if elems[1][0] == "{" and elems[1][-1] == "}":  # Adjacency-list format
        for i in range(1, len(elems)):
            u = vertices[i - 1]
            adj_list_str = elems[i].lstrip("{").rstrip("}")
            if not adj_list_str.strip():
                continue
            for neighbor in (int(tok) for tok in adj_list_str.split(",")):
                G_gt.add_edge(u, neighbor)
    else:  # Edge-list format
        int_elems = [int(elem) for elem in elems]
        for i in range(1, len(int_elems), 2):
            u_idx, v_idx = int_elems[i], int_elems[i + 1]
            G_gt.add_edge(vertices[u_idx], vertices[v_idx])

    return G_gt


def filter_graph_by_root(G_gt: gt.Graph, root_vertex: gt.Vertex) -> gt.Graph:
    """Returns the pruned subgraph reachable from ``root_vertex``."""
    reachable = gt.topology.label_out_component(G_gt, root_vertex)
    subgraph_view = gt.GraphView(G_gt, vfilt=reachable)
    return gt.Graph(subgraph_view, prune=True)


def build_gt_graph_from_graph_dict(graph_data: dict[str, Any]) -> gt.Graph:
    """Builds a graph-tool Graph from a dict in the MongoDB/export graph format."""
    if "num_of_vertices" not in graph_data:
        raise ValueError("Missing 'num_of_vertices' field in graph data")
    if "vertices" not in graph_data:
        raise ValueError("Missing 'vertices' field in graph data")

    n = graph_data["num_of_vertices"]
    vertices_data = graph_data["vertices"]

    for vertex_data in vertices_data:
        if "name" not in vertex_data:
            raise ValueError("Vertex data missing 'name' field")

    G_gt = gt.Graph(directed=True)
    vertices = [G_gt.add_vertex() for _ in range(n)]

    for v in range(n):
        for w in vertices_data[v]["N"]:
            G_gt.add_edge(vertices[v], vertices[w])

    vertex_metadata_keys = {
        field
        for entry in vertices_data
        for field in entry
        if field not in _RESERVED_VERTEX_FIELDS
    }

    for prop_name in vertex_metadata_keys:
        G_gt.vertex_properties[prop_name] = G_gt.new_vertex_property("object")

    for i, entry in enumerate(vertices_data):
        for prop_name in vertex_metadata_keys:
            G_gt.vertex_properties[prop_name][i] = entry.get(
                prop_name, EMPTY_PROPERTY_FIELD
            )

    return G_gt


def build_graph_from_json_contents(raw_contents: str) -> gt.Graph:
    """Builds a graph-tool Graph from a JSON string in the MongoDB/export format."""
    return build_gt_graph_from_graph_dict(json.loads(raw_contents))


def load_graph_from_uploaded_file(
    file: Any,
    root_namespace: str | None = None,
) -> tuple[
    gt.Graph | None,
    str | None,
    Any,
    gt.Graph | None,
    dict[str, tuple[str, gt.Vertex]] | None,
]:
    """Builds a graph-tool Graph from an uploaded file object.

    Returns ``(G_gt, root_id, godag, full_graph, roots)``.
    For OBO files, ``full_graph`` and ``roots`` are retained so categories can
    be switched later without re-parsing.
    """
    ext = file.filename.rsplit(".", 1)[-1].lower()
    raw_contents = file.read().decode("utf-8")

    if ext == "obo":
        G_gt_full, roots, godag = build_gt_graph_from_obo(raw_contents)

        root_id: str | None = None
        G_gt = G_gt_full
        if root_namespace is not None:
            root_id, root_vertex = roots.get(root_namespace, (None, None))
            if root_vertex is None:
                raise ValueError(
                    f"The file does not contain ontology {root_namespace!r}"
                )
            G_gt = filter_graph_by_root(G_gt_full, root_vertex)

        return G_gt, root_id, godag, G_gt_full, roots

    if ext == "json":
        return build_graph_from_json_contents(raw_contents), None, None, None, None

    if ext == "txt":
        return build_graph_from_txt(raw_contents), None, None, None, None

    raise ValueError(f"Unsupported file type: {ext}")
