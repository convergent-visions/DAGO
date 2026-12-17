"""CLI entry point that reorders the colour hierarchy using the QAP heuristic.

Invoked by the C++ layout service as:
    python3 /app/py_qap_solving_scripts/biq_bin_qap_solver.py <input_file>

Prints one ``<old_colour>><new_colour>`` mapping per line to stdout.
"""

from __future__ import annotations

import sys
from collections import deque

import numpy as np
from scipy import sparse

try:
    from .colour_hierarchy_node import ColourHierarchyNode
    from .computed_matrix import ComputedMatrix
    from .hierarchy_io import build_F_matrix, read_colour_hierarchy_from_file
    from .primitive_try_qap_solve import (
        primitive_try_qap_solve,
        primitve_try_qap_solve_with_borders_fixed,
    )
except ImportError:
    from colour_hierarchy_node import ColourHierarchyNode
    from computed_matrix import ComputedMatrix
    from hierarchy_io import build_F_matrix, read_colour_hierarchy_from_file
    from primitive_try_qap_solve import (
        primitive_try_qap_solve,
        primitve_try_qap_solve_with_borders_fixed,
    )

__all__ = [
    "build_F_matrix",
    "fill_colour_remapping_by_performing_qap",
    "read_colour_hierarchy_from_file",
]

_DISTANCE_MATRIX = ComputedMatrix(lambda i, j: abs(i - j))


def _extract_children_flow_matrix(
    child_colours: list[int],
    F_matrix: sparse.csr_matrix,
) -> np.ndarray:
    """Extracts the dense ``n x n`` flow submatrix for ``child_colours``."""
    n = len(child_colours)
    if n == 0:
        return np.zeros((0, 0), dtype=float)
    return F_matrix[child_colours][:, child_colours].toarray()


def _build_bordered_flow_matrix(
    node: ColourHierarchyNode,
    F_matrix: sparse.csr_matrix,
) -> np.ndarray:
    """Builds the ``(n + 2) x (n + 2)`` flow matrix with artificial border groups."""
    child_colours = [child.colour for child in node.children_nodes]
    n = len(child_colours)
    F_sub = np.zeros((n + 2, n + 2), dtype=float)
    if n == 0:
        return F_sub

    F_sub[:n, :n] = F_matrix[child_colours][:, child_colours].toarray()
    child_rows = F_matrix[child_colours]

    left_colours: list[int] = []
    right_colours: list[int] = []
    ancestor = node.parent
    current = node
    while ancestor is not None:
        side = left_colours
        for sibling in ancestor.children_nodes:
            if sibling.colour == current.colour:
                side = right_colours
            else:
                side.append(sibling.colour)
        current = ancestor
        ancestor = ancestor.parent

    if left_colours:
        left_flows = np.asarray(child_rows[:, left_colours].sum(axis=1)).ravel()
        F_sub[:n, n] += left_flows
        F_sub[n, :n] += left_flows

    if right_colours:
        right_flows = np.asarray(child_rows[:, right_colours].sum(axis=1)).ravel()
        # NOTE: Pre-existing bug accumulates right-border flows into index
        # ``n - 1`` instead of ``n + 1``; preserved so layouts stay identical.
        F_sub[:n, n - 1] += right_flows
        F_sub[n - 1, :n] += right_flows

    return F_sub


def _apply_child_ordering(
    node: ColourHierarchyNode,
    positions: list[int],
    colour_remapping: list[int],
    counter: int,
) -> int:
    """Writes new colour indices for ``node``'s children in solved position order."""
    ordered_children = sorted(enumerate(positions), key=lambda pair: pair[1])
    for child_idx, _ in ordered_children:
        child_colour = node.children_nodes[child_idx].colour
        colour_remapping[child_colour] = counter
        counter += 1
    return counter


def fill_colour_remapping_by_performing_qap(
    colour_remapping: list[int],
    colour_hierarchy_root: ColourHierarchyNode,
    F_matrix: sparse.csr_matrix,
    biq_bin_source_filepath: str = "",
    max_cut_problem_transformation_filepath: str = "",
) -> None:
    """Populates ``colour_remapping`` top-down using the greedy QAP heuristic.

    The final two filepath parameters are kept for signature compatibility with
    older callers and are unused now that the heuristic always handles every
    subproblem.
    """
    del biq_bin_source_filepath, max_cut_problem_transformation_filepath

    queue: deque[ColourHierarchyNode] = deque([colour_hierarchy_root])
    colour_remapping[colour_hierarchy_root.colour] = 0
    counter = 1

    while queue:
        node = queue.popleft()

        if node.parent is None:
            child_colours = [child.colour for child in node.children_nodes]
            F_sub = _extract_children_flow_matrix(child_colours, F_matrix)
            positions, _ = primitive_try_qap_solve(F_sub, _DISTANCE_MATRIX)
        else:
            F_sub = _build_bordered_flow_matrix(node, F_matrix)
            positions, _ = primitve_try_qap_solve_with_borders_fixed(
                F_matrix=F_sub, D_matrix=_DISTANCE_MATRIX
            )

        assert positions is not None
        counter = _apply_child_ordering(node, positions, colour_remapping, counter)

        node.children_nodes.sort(key=lambda child: colour_remapping[child.colour])
        queue.extend(node.children_nodes)


def main(argv: list[str] | None = None) -> None:
    args = sys.argv if argv is None else argv
    if len(args) < 2:
        raise ValueError("No file with contents for qap specified")

    input_problem_file_path = args[1]
    with open(input_problem_file_path) as input_problem_file:
        colour_hierarchy_root, max_colour_index = read_colour_hierarchy_from_file(
            input_problem_file
        )
        F_matrix, row_count, col_count = build_F_matrix(input_problem_file)
        if row_count != col_count:
            raise RuntimeError(
                f"Matrix must be square, not of shape ({row_count}, {col_count})"
            )

    colour_remapping = list(range(max_colour_index + 1))
    if colour_hierarchy_root is not None:
        fill_colour_remapping_by_performing_qap(
            colour_remapping,
            colour_hierarchy_root,
            F_matrix,
        )

    for old_colour, new_colour in enumerate(colour_remapping):
        print(f"{old_colour}>{new_colour}")
    print()


if __name__ == "__main__":
    main()
