"""gRPC client for requesting hierarchical layouts from the C++ backend."""

from __future__ import annotations

import logging
import os

import graph_tool as gt
import grpc
import py_to_cpp_backend_pb2
import py_to_cpp_backend_pb2_grpc

from .params import LayoutTuningParams

LayoutPositionsT = list[tuple[float, float]]


def layout_params_to_proto(
    params: LayoutTuningParams,
) -> py_to_cpp_backend_pb2.LayoutParams:
    """Serializes ``LayoutTuningParams`` into the gRPC protobuf message."""
    colourer = params.graph_colourer
    drawer = params.layout_drawer

    return py_to_cpp_backend_pb2.LayoutParams(
        graph_colourer=py_to_cpp_backend_pb2.GraphColourerParams(
            d_edges_threshold_coeff=colourer.d_edges_threshold_coeff,
            min_cum_count_of_vertices=colourer.min_cum_count_of_vertices,
            merge_common_vertices_threshold=colourer.merge_common_vertices_threshold,
            min_number_of_vertices_at_starting_level=(
                colourer.min_number_of_vertices_at_starting_level
            ),
        ),
        layout_drawer=py_to_cpp_backend_pb2.LayoutDrawerParams(
            x_interspring_weight=drawer.x_interspring_weight,
            x_interspring_power=drawer.x_interspring_power,
            interspring_upwards_transfer_coeff=(
                drawer.interspring_upwards_transfer_coeff
            ),
            box_width_coeff=drawer.box_width_coeff,
            noise_interval_width_percentage=drawer.noise_interval_width_percentage,
            nested_colour_child_padding=drawer.nested_colour_child_padding,
            min_required_distance_between_adjacent_levels=(
                drawer.min_required_distance_between_adjacent_levels
            ),
        ),
    )


def send_layout_computation_request_to_grpc_server(
    G_gt: gt.Graph,
    server_ip_addr: str,
    server_port: int,
    logger: logging.Logger | None = None,
    *,
    layout_params: LayoutTuningParams,
) -> LayoutPositionsT:
    """Sends graph edges and tuning parameters to the C++ gRPC layout server."""
    if logger is not None:
        logger.debug(
            "Preparing to call layout computation rpc on grpc server at %s:%s",
            server_ip_addr,
            server_port,
        )

    num_vertices = G_gt.num_vertices()
    edges = [
        py_to_cpp_backend_pb2.Edge(srcVertexIndex=u, destVertexIndex=v)
        for u in range(num_vertices)
        for v in G_gt.get_out_neighbors(u)
    ]

    edge_list = py_to_cpp_backend_pb2.EdgeList(
        edges=edges,
        layout_params=layout_params_to_proto(layout_params),
        num_vertices=num_vertices,
    )
    with grpc.insecure_channel(f"{server_ip_addr}:{server_port}") as channel:
        stub = py_to_cpp_backend_pb2_grpc.GraphLayoutServiceStub(channel)
        worker_timeout = float(os.getenv("GUNICORN_TIMEOUT", "1200"))
        timeout = min(300.0, worker_timeout / 2) if worker_timeout > 0 else 300.0
        response = stub.computeGraphLayout(edge_list, timeout=timeout)

    if logger is not None:
        logger.debug(
            "GRPC server at %s:%s computed layout for requested graph",
            server_ip_addr,
            server_port,
        )

    layout_positions: LayoutPositionsT = [
        (coord.x, coord.y) for coord in response.layoutPositions
    ]

    if logger is not None:
        logger.info(
            "Layout computation request on grpc server at %s:%s ended in success",
            server_ip_addr,
            server_port,
        )

    return layout_positions
