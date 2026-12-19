"""Immutable parameter dataclasses for the hierarchical layout pipeline."""

from __future__ import annotations

from collections.abc import Mapping
from dataclasses import dataclass, replace


@dataclass(frozen=True)
class GraphColourerParams:
    d_edges_threshold_coeff: int
    min_cum_count_of_vertices: int
    merge_common_vertices_threshold: int
    min_number_of_vertices_at_starting_level: int


@dataclass(frozen=True)
class LayoutDrawerParams:
    x_interspring_weight: float
    x_interspring_power: float
    interspring_upwards_transfer_coeff: float

    box_width_coeff: float
    noise_interval_width_percentage: float

    nested_colour_child_padding: float
    min_required_distance_between_adjacent_levels: float


@dataclass(frozen=True)
class LayoutTuningParams:
    graph_colourer: GraphColourerParams
    layout_drawer: LayoutDrawerParams

    def scale_drawer_fields(
        self, multipliers: Mapping[str, float]
    ) -> LayoutTuningParams:
        """Returns a copy with selected drawer parameters scaled by ``multipliers``."""
        if not multipliers:
            return self
        drawer = self.layout_drawer
        scaled = {
            name: getattr(drawer, name) * multiplier
            for name, multiplier in multipliers.items()
        }
        return replace(self, layout_drawer=replace(drawer, **scaled))
