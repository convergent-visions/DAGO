"""Validation and application of user-supplied layout multiplier overrides."""

from __future__ import annotations

import math

from .params import LayoutTuningParams

LAYOUT_OVERRIDE_FIELDS = frozenset(
    {
        "box_width_coeff",
        "min_required_distance_between_adjacent_levels",
        "nested_colour_child_padding",
    }
)


def validate_layout_overrides(value: object) -> dict[str, float]:
    """Validates user layout multipliers and coerces them to floats."""
    if not isinstance(value, dict):
        raise ValueError("layout_overrides must be an object")
    if value.keys() - LAYOUT_OVERRIDE_FIELDS:
        raise ValueError("Unsupported layout setting")

    result: dict[str, float] = {}
    for name, multiplier in value.items():
        if (
            isinstance(multiplier, bool)
            or not isinstance(multiplier, (int, float))
            or not math.isfinite(multiplier)
            or not 0.5 <= multiplier <= 2.0
        ):
            raise ValueError(f"{name} must be a finite number between 0.5 and 2.0")
        result[name] = float(multiplier)
    return result


def apply_layout_overrides(
    params: LayoutTuningParams, overrides: dict[str, float]
) -> LayoutTuningParams:
    """Validates and applies multiplier overrides to ``params``."""
    validated = validate_layout_overrides(overrides)
    return params.scale_drawer_fields(validated)
