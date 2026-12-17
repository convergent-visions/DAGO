"""A matrix whose cells are computed on demand instead of being stored."""

from __future__ import annotations

from collections.abc import Callable


class ComputedMatrix:
    """A read-only matrix that derives every cell from its indices.

    The QAP subproblems need the distance matrix ``D[k, l] = |k - l|``. It is
    defined for every pair of positions, is never written to, and would cost
    an O(n^2) allocation to materialise, so each cell is computed on access
    instead.

    Note:
        The greedy heuristic the backend actually runs never indexes this
        matrix: it assumes ``|k - l|`` directly in its cost formulas. Only the
        solver branches that no longer execute read cells from it.
    """

    __slots__ = ("_cell_value",)

    def __init__(self, cell_value: Callable[[int, int], float]) -> None:
        """
        Args:
            cell_value (Callable[[int, int], float]): Returns the cell at a
                given row and column. Called once per access, so it must be
                cheap and free of side effects.
        """
        self._cell_value = cell_value

    def __getitem__(self, cell: tuple[int, int]) -> float:
        """Returns the value at ``(row, column)``.

        Args:
            cell (tuple[int, int]): The row and column to read.

        Returns:
            float: Whatever ``cell_value`` returns for those indices.
        """
        row, column = cell
        return self._cell_value(row, column)
