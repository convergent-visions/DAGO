"""Experimental Gurobi-based exact QAP solver (disabled by default for licensing).

NOTE:
Gurobipy requires a license for use of any nature that is not strictly
educational, so this script is not invoked by the backend. Enable or run it at
your own risk; using Gurobipy without a valid license may violate Gurobi's
license terms.
"""

from __future__ import annotations

import sys
from collections import deque

import gurobipy as gurobi
import numpy as np
from scipy import sparse

try:
    from .colour_hierarchy_node import ColourHierarchyNode
    from .computed_matrix import ComputedMatrix
    from .hierarchy_io import build_F_matrix, read_colour_hierarchy_from_file
except ImportError:
    from colour_hierarchy_node import ColourHierarchyNode
    from computed_matrix import ComputedMatrix
    from hierarchy_io import build_F_matrix, read_colour_hierarchy_from_file

__all__ = [
    "build_F_matrix",
    "fill_colour_remapping_by_performing_qap",
    "read_colour_hierarchy_from_file",
]

_DISTANCE_MATRIX = ComputedMatrix(lambda i, j: abs(i - j))


def fill_colour_remapping_by_performing_qap(
    colour_remapping: list[int],
    colour_hierarchy_root: ColourHierarchyNode,
    F_matrix: sparse.csr_matrix,
) -> None:
    """Solves each hierarchy level with Gurobi and fills ``colour_remapping``."""
    queue: deque[ColourHierarchyNode] = deque([colour_hierarchy_root])
    colour_remapping[colour_hierarchy_root.colour] = 0
    counter = 1

    while queue:
        node = queue.popleft()
        n_children = len(node.children_nodes)
        if n_children <= 2:
            continue

        child_colours = [child.colour for child in node.children_nodes]

        if node.parent is None:
            F_sub = F_matrix[child_colours][:, child_colours].toarray()

            model = gurobi.Model("QAP")
            x = model.addVars(n_children, n_children, vtype=gurobi.GRB.BINARY, name="x")

            objective = gurobi.quicksum(
                F_sub[i, j] * _DISTANCE_MATRIX[k, pos] * x[i, k] * x[j, pos]
                for i in range(n_children)
                for j in range(n_children)
                for k in range(n_children)
                for pos in range(n_children)
            )
            model.setObjective(objective, gurobi.GRB.MINIMIZE)

            for i in range(n_children):
                model.addConstr(
                    gurobi.quicksum(x[i, k] for k in range(n_children)) == 1
                )
            for k in range(n_children):
                model.addConstr(
                    gurobi.quicksum(x[i, k] for i in range(n_children)) == 1
                )

            model.optimize()
            assignment = [(i, i) for i in range(n_children)]
            if model.Status == gurobi.GRB.OPTIMAL:
                assignment = [
                    (i, k)
                    for i in range(n_children)
                    for k in range(n_children)
                    if x[i, k].X == 1
                ]

            assignment.sort(key=lambda pair: pair[1])
            for i, _ in assignment:
                colour_remapping[node.children_nodes[i].colour] = counter
                counter += 1
        else:
            F_sub = np.zeros((n_children + 2, n_children + 2), dtype=float)
            F_sub[:n_children, :n_children] = F_matrix[child_colours][
                :, child_colours
            ].toarray()

            ancestor = node.parent
            current = node
            while ancestor is not None:
                left_of_p: list[int] = []
                right_of_p: list[int] = []
                side = left_of_p
                for child in ancestor.children_nodes:
                    if child.colour == current.colour:
                        side = right_of_p
                    else:
                        side.append(child.colour)

                for i, colour_a in enumerate(child_colours):
                    for left_colour in left_of_p:
                        flow = F_matrix[colour_a, left_colour]
                        F_sub[i, n_children] += flow
                        F_sub[n_children, i] += flow
                    for right_colour in right_of_p:
                        flow = F_matrix[colour_a, right_colour]
                        # NOTE: Pre-existing index n_children - 1 (instead of
                        # n_children + 1) preserved as in biq_bin_qap_solver.
                        F_sub[i, n_children - 1] += flow
                        F_sub[n_children - 1, i] += flow

                current = ancestor
                ancestor = ancestor.parent

            model = gurobi.Model("QAP_with_linear")
            x = model.addVars(n_children, n_children, vtype=gurobi.GRB.BINARY, name="x")

            C = ComputedMatrix(
                lambda row, col, n_=n_children: (
                    float("inf")
                    if ((row == n_ and col != 0) or (row == n_ + 1 and col != n_ + 1))
                    else 0
                )
            )

            base_objective = gurobi.quicksum(
                F_sub[i, j] * _DISTANCE_MATRIX[k, pos] * x[i, k] * x[j, pos]
                for i in range(n_children + 2)
                for j in range(n_children + 2)
                for k in range(n_children + 2)
                for pos in range(n_children + 2)
            )
            linear_term = gurobi.quicksum(
                C[i, k] * x[i, k] + C[j, pos] * x[j, pos]
                for i in range(n_children + 2)
                for j in range(n_children + 2)
                for k in range(n_children + 2)
                for pos in range(n_children + 2)
            )
            model.setObjective(base_objective + linear_term, gurobi.GRB.MINIMIZE)

            for i in range(n_children):
                model.addConstr(
                    gurobi.quicksum(x[i, k] for k in range(n_children + 2)) == 1
                )
            for k in range(n_children):
                model.addConstr(
                    gurobi.quicksum(x[i, k] for i in range(n_children + 2)) == 1
                )

            model.optimize()
            assignment = [(i, i) for i in range(n_children + 2)]
            if model.Status == gurobi.GRB.OPTIMAL:
                assignment = [
                    (i, k)
                    for i in range(n_children + 2)
                    for k in range(n_children + 2)
                    if x[i, k].X > 0.5
                ]

            assignment.sort(key=lambda pair: pair[1])
            for i, _ in assignment:
                if i >= n_children:
                    continue
                colour_remapping[node.children_nodes[i].colour] = counter
                counter += 1

        node.children_nodes.sort(key=lambda child: colour_remapping[child.colour])
        queue.extend(node.children_nodes)


def main(argv: list[str] | None = None) -> None:
    args = sys.argv if argv is None else argv
    if len(args) < 2:
        raise ValueError("No file with contents for qap specified")

    file_path = args[1]
    with open(file_path) as file:
        _, max_colour_index = read_colour_hierarchy_from_file(file)
        _, row_count, col_count = build_F_matrix(file)
        if row_count != col_count:
            raise RuntimeError(
                f"Matrix must be square, not of shape ({row_count}, {col_count})"
            )

    colour_remapping = list(range(max_colour_index + 1))
    for old_colour, new_colour in enumerate(colour_remapping):
        print(f"{old_colour}>{new_colour}", sep=" ")
    print()


if __name__ == "__main__":
    main()
