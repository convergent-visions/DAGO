"""Shared pytest fixtures and lightweight shims for running tests without Docker."""

from __future__ import annotations

import importlib.util
import sys
import types
from collections import deque
from pathlib import Path
from typing import Any

import numpy as np

SRC_DIR = Path(__file__).resolve().parents[1] / "src"
if str(SRC_DIR) not in sys.path:
    sys.path.insert(0, str(SRC_DIR))


class FakeVertex:
    """Minimal stand-in for ``graph_tool.Vertex``."""

    def __init__(self, graph: FakeGraph, index: int) -> None:
        self._graph = graph
        self._index = index

    def __int__(self) -> int:
        return self._index

    def __index__(self) -> int:
        return self._index

    def __eq__(self, other: object) -> bool:
        if isinstance(other, FakeVertex):
            return self._index == other._index
        if isinstance(other, int):
            return self._index == other
        return NotImplemented

    def __hash__(self) -> int:
        return hash(self._index)

    def in_degree(self) -> int:
        return len(self._graph._in_edges[self._index])

    def out_degree(self) -> int:
        return len(self._graph._out_edges[self._index])


class FakeEdge:
    """Minimal stand-in for ``graph_tool.Edge``."""

    def __init__(self, src: FakeVertex, dst: FakeVertex) -> None:
        self._src = src
        self._dst = dst

    def source(self) -> FakeVertex:
        return self._src

    def target(self) -> FakeVertex:
        return self._dst


class FakePropertyMap:
    """Minimal stand-in for ``graph_tool.VertexPropertyMap``."""

    def __init__(self, values: list[Any]) -> None:
        self._values = values

    def __getitem__(self, v: Any) -> Any:
        return self._values[int(v)]

    def __setitem__(self, v: Any, value: Any) -> None:
        idx = int(v)
        while len(self._values) <= idx:
            self._values.append(None)
        self._values[idx] = value

    def __iter__(self):
        return iter(self._values)

    def __len__(self) -> int:
        return len(self._values)

    def copy(self) -> FakePropertyMap:
        return FakePropertyMap(list(self._values))

    @property
    def a(self) -> np.ndarray:
        return np.asarray(self._values)


class FakeGraphView:
    """Minimal stand-in for ``graph_tool.GraphView``."""

    def __init__(self, base: FakeGraph, vfilt: FakePropertyMap) -> None:
        self.base = base
        self.vfilt = vfilt


class FakeGraph:
    """Minimal stand-in for ``graph_tool.Graph`` sufficient for unit tests."""

    def __init__(
        self,
        source: FakeGraphView | None = None,
        *,
        directed: bool = True,
        prune: bool = False,
    ) -> None:
        self.directed = directed
        self._out_edges: list[list[int]] = []
        self._in_edges: list[list[int]] = []
        self._edge_list: list[tuple[int, int]] = []
        self.vertex_properties: dict[str, FakePropertyMap] = {}

        if isinstance(source, FakeGraphView) and prune:
            base = source.base
            kept = [i for i in range(base.num_vertices()) if source.vfilt[i]]
            remap = {old: new for new, old in enumerate(kept)}
            for _ in kept:
                self.add_vertex()
            for u, v in base._edge_list:
                if u in remap and v in remap:
                    self.add_edge(remap[u], remap[v])
            for name, prop in base.vertex_properties.items():
                self.vertex_properties[name] = FakePropertyMap(
                    [prop[old] for old in kept]
                )

    def add_vertex(self) -> FakeVertex:
        idx = len(self._out_edges)
        self._out_edges.append([])
        self._in_edges.append([])
        return FakeVertex(self, idx)

    def add_edge(self, u: int | FakeVertex, v: int | FakeVertex) -> None:
        ui, vi = int(u), int(v)
        self._out_edges[ui].append(vi)
        self._in_edges[vi].append(ui)
        self._edge_list.append((ui, vi))

    def num_vertices(self) -> int:
        return len(self._out_edges)

    def num_edges(self) -> int:
        return len(self._edge_list)

    def __len__(self) -> int:
        return self.num_vertices()

    def vertex(self, idx: int) -> FakeVertex:
        return FakeVertex(self, int(idx))

    def vertices(self) -> list[FakeVertex]:
        return [FakeVertex(self, i) for i in range(self.num_vertices())]

    def edges(self) -> list[FakeEdge]:
        return [
            FakeEdge(FakeVertex(self, u), FakeVertex(self, v))
            for u, v in self._edge_list
        ]

    def get_out_neighbors(self, u: int | FakeVertex) -> list[int]:
        return list(self._out_edges[int(u)])

    def new_vertex_property(self, _value_type: str) -> FakePropertyMap:
        return FakePropertyMap([None] * self.num_vertices())

    @property
    def vertex_index(self) -> FakePropertyMap:
        return FakePropertyMap(list(range(self.num_vertices())))


def _fake_shortest_distance(
    G: FakeGraph,
    source: int | FakeVertex,
    directed: bool = True,
    pred_map: FakePropertyMap | None = None,
) -> FakePropertyMap | tuple[FakePropertyMap, FakePropertyMap]:
    del directed
    infinity = 2_147_483_647
    n = G.num_vertices()
    dists = [infinity] * n
    preds = list(range(n)) if pred_map is None else list(pred_map)
    src = int(source)
    dists[src] = 0
    preds[src] = src

    queue: deque[int] = deque([src])
    while queue:
        u = queue.popleft()
        for w in G.get_out_neighbors(u):
            if dists[w] == infinity:
                dists[w] = dists[u] + 1
                preds[w] = u
                queue.append(w)

    dist_pm = FakePropertyMap(dists)
    if pred_map is not None:
        return dist_pm, FakePropertyMap(preds)
    return dist_pm


def _fake_label_out_component(G: FakeGraph, root: int | FakeVertex) -> FakePropertyMap:
    n = G.num_vertices()
    visited = [0] * n
    src = int(root)
    visited[src] = 1
    queue: deque[int] = deque([src])
    while queue:
        u = queue.popleft()
        for w in G.get_out_neighbors(u):
            if not visited[w]:
                visited[w] = 1
                queue.append(w)
    return FakePropertyMap(visited)


def _install_missing_runtime_shims() -> None:
    """Installs minimal module stubs only when Docker-only packages are absent."""
    if (
        importlib.util.find_spec("graph_tool") is None
        and "graph_tool" not in sys.modules
    ):
        gt_mod = types.ModuleType("graph_tool")
        gt_top_mod = types.ModuleType("graph_tool.topology")
        gt_mod.Graph = FakeGraph
        gt_mod.GraphView = FakeGraphView
        gt_mod.Vertex = FakeVertex
        gt_mod.VertexPropertyMap = FakePropertyMap
        gt_top_mod.shortest_distance = _fake_shortest_distance
        gt_top_mod.label_out_component = _fake_label_out_component
        gt_mod.topology = gt_top_mod
        sys.modules["graph_tool"] = gt_mod
        sys.modules["graph_tool.topology"] = gt_top_mod

    if importlib.util.find_spec("obonet") is None and "obonet" not in sys.modules:
        obonet_mod = types.ModuleType("obonet")
        obonet_mod.read_obo = lambda *_args, **_kwargs: None
        sys.modules["obonet"] = obonet_mod

    if importlib.util.find_spec("goatools") is None and "goatools" not in sys.modules:
        goatools_mod = types.ModuleType("goatools")
        obo_parser_mod = types.ModuleType("goatools.obo_parser")

        class _FakeGODag:
            def __init__(self, path: str) -> None:
                self.path = path

        obo_parser_mod.GODag = _FakeGODag
        goatools_mod.obo_parser = obo_parser_mod
        sys.modules["goatools"] = goatools_mod
        sys.modules["goatools.obo_parser"] = obo_parser_mod

    if importlib.util.find_spec("grpc") is None and "grpc" not in sys.modules:
        grpc_mod = types.ModuleType("grpc")

        class RpcError(Exception):
            pass

        grpc_mod.RpcError = RpcError
        grpc_mod.insecure_channel = lambda *_args, **_kwargs: None
        sys.modules["grpc"] = grpc_mod

    if (
        importlib.util.find_spec("py_to_cpp_backend_pb2") is None
        and "py_to_cpp_backend_pb2" not in sys.modules
    ):
        pb2_mod = types.ModuleType("py_to_cpp_backend_pb2")
        for msg_name in (
            "GraphColourerParams",
            "LayoutDrawerParams",
            "LayoutParams",
            "Edge",
            "EdgeList",
        ):
            setattr(
                pb2_mod,
                msg_name,
                type(
                    msg_name,
                    (),
                    {
                        "__init__": lambda self, **kwargs: self.__dict__.update(kwargs),
                    },
                ),
            )
        sys.modules["py_to_cpp_backend_pb2"] = pb2_mod

    if (
        importlib.util.find_spec("py_to_cpp_backend_pb2_grpc") is None
        and "py_to_cpp_backend_pb2_grpc" not in sys.modules
    ):
        pb2_grpc_mod = types.ModuleType("py_to_cpp_backend_pb2_grpc")

        class GraphLayoutServiceStub:
            def __init__(self, channel: Any) -> None:
                self.channel = channel

        pb2_grpc_mod.GraphLayoutServiceStub = GraphLayoutServiceStub
        sys.modules["py_to_cpp_backend_pb2_grpc"] = pb2_grpc_mod

    if importlib.util.find_spec("pymongo") is None and "pymongo" not in sys.modules:
        pymongo_mod = types.ModuleType("pymongo")
        errors_mod = types.ModuleType("pymongo.errors")

        class PyMongoError(Exception):
            pass

        class DuplicateKeyError(PyMongoError):
            pass

        class OperationFailure(PyMongoError):
            def __init__(self, message: str = "", code: int | None = None) -> None:
                super().__init__(message)
                self.code = code

        errors_mod.PyMongoError = PyMongoError
        errors_mod.DuplicateKeyError = DuplicateKeyError
        errors_mod.OperationFailure = OperationFailure

        pymongo_mod.ASCENDING = 1
        pymongo_mod.DESCENDING = -1
        pymongo_mod.errors = errors_mod
        pymongo_mod.MongoClient = lambda *_args, **_kwargs: {}
        sys.modules["pymongo"] = pymongo_mod
        sys.modules["pymongo.errors"] = errors_mod

    if importlib.util.find_spec("bson") is None and "bson" not in sys.modules:
        bson_mod = types.ModuleType("bson")
        oid_mod = types.ModuleType("bson.objectid")

        class FakeObjectId(str):
            @staticmethod
            def is_valid(val: Any) -> bool:
                if isinstance(val, FakeObjectId):
                    return True
                if not isinstance(val, str) or len(val) != 24:
                    return False
                try:
                    int(val, 16)
                    return True
                except ValueError:
                    return False

        oid_mod.ObjectId = FakeObjectId
        bson_mod.objectid = oid_mod
        sys.modules["bson"] = bson_mod
        sys.modules["bson.objectid"] = oid_mod

    if importlib.util.find_spec("flask") is None and "flask" not in sys.modules:
        flask_mod = types.ModuleType("flask")

        class FakeBlueprint:
            def __init__(self, name: str, import_name: str) -> None:
                self.name = name
                self.import_name = import_name

            def route(self, _rule: str, **_kwargs: Any):
                def decorator(fn: Any) -> Any:
                    return fn

                return decorator

        flask_mod.Blueprint = FakeBlueprint
        flask_mod.Response = lambda body, **_kw: body
        flask_mod.current_app = types.SimpleNamespace(config={})
        flask_mod.jsonify = lambda payload: payload
        flask_mod.redirect = lambda location, code=302: (location, code)
        flask_mod.request = types.SimpleNamespace()
        flask_mod.stream_with_context = lambda gen: gen
        sys.modules["flask"] = flask_mod


_install_missing_runtime_shims()


def make_graph(*, directed: bool = True) -> Any:
    """Returns a real ``graph_tool.Graph`` when available, otherwise ``FakeGraph``."""
    import graph_tool as gt

    return gt.Graph(directed=directed)
