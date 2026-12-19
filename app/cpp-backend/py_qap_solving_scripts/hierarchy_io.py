"""Parsers for the hierarchy and flow-matrix input files passed to the QAP solver."""

from __future__ import annotations

from typing import TextIO

from scipy import sparse

try:
    from .colour_hierarchy_node import ColourHierarchyNode
    from .stack import Stack
except ImportError:
    from colour_hierarchy_node import ColourHierarchyNode
    from stack import Stack


def read_colour_hierarchy_from_file(
    file: TextIO,
) -> tuple[ColourHierarchyNode | None, int]:
    """Reads the indented colour hierarchy tree up to the first blank line.

    Each non-empty line has the form ``<dashes> <colour_index>``, where the
    number of dashes is the 1-based depth in the tree.

    Args:
        file (TextIO): Input stream positioned at the start of the hierarchy.

    Returns:
        tuple[ColourHierarchyNode | None, int]: The root node (or ``None`` if
            the section is empty) and the highest colour index encountered.

    Raises:
        RuntimeError: If indentation increases by more than one level at once.
    """
    stack: Stack[ColourHierarchyNode] = Stack()
    root: ColourHierarchyNode | None = None
    current_indent = 0
    max_colour_index = -1

    while True:
        line = file.readline().strip()
        if not line:
            break

        indent_part, colour_str = line.split(sep=" ")
        new_indent = len(indent_part)
        colour = int(colour_str.strip())
        max_colour_index = max(max_colour_index, colour)

        if current_indent == 0:
            root = ColourHierarchyNode(colour)
            stack.emplace(root)
        elif new_indent <= current_indent:
            for _ in range(current_indent - new_indent + 1):
                stack.pop()
            stack.emplace(stack.peek_top().add_child(colour))
        elif new_indent == current_indent + 1:
            stack.emplace(stack.peek_top().add_child(colour))
        else:
            raise RuntimeError("Indent increased by more than one, which is invalid")

        current_indent = new_indent

    return root, max_colour_index


def build_F_matrix(file: TextIO) -> tuple[sparse.csr_matrix, int, int]:
    """Reads the symmetric sparse flow matrix from the remainder of the file.

    Uses a dictionary to preserve last-write-wins semantics for duplicate
    coordinate pairs without allocating a dense ``row_count x col_count`` array.

    Args:
        file (TextIO): Input stream positioned at the ``<rows> <cols>`` header.

    Returns:
        tuple[sparse.csr_matrix, int, int]: The symmetric CSR flow matrix and
            its declared ``(row_count, col_count)`` dimensions.
    """
    header = file.readline()
    row_str, col_str = header.split(sep=" ")
    row_count = int(row_str.strip())
    col_count = int(col_str.strip())
    file.readline()  # Skip empty separator line.

    entries: dict[tuple[int, int], float] = {}
    while True:
        line = file.readline()
        if line == "":
            break
        _, c1_str, c2_str, val_str = line.split(sep=" ")
        c1 = int(c1_str)
        c2 = int(c2_str)
        val = float(int(val_str.strip()))
        entries[(c1, c2)] = val
        entries[(c2, c1)] = val

    if entries:
        rows, cols = zip(*entries.keys(), strict=True)
        values = list(entries.values())
        matrix = sparse.csr_matrix(
            (values, (rows, cols)),
            shape=(row_count, col_count),
            dtype=float,
        )
    else:
        matrix = sparse.csr_matrix((row_count, col_count), dtype=float)

    return matrix, row_count, col_count
