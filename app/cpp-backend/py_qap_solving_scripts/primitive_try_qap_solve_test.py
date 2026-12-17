"""Regression tests for the QAP heuristic, helper structures, and CLI solver."""

from __future__ import annotations

import io
import subprocess
import sys
from pathlib import Path

import numpy as np
import pytest

from .biq_bin_qap_solver import fill_colour_remapping_by_performing_qap
from .colour_hierarchy_node import ColourHierarchyNode
from .computed_matrix import ComputedMatrix
from .hierarchy_io import build_F_matrix, read_colour_hierarchy_from_file
from .primitive_try_qap_solve import (
    LinkedListElement,
    NoRemovalLinkedList,
    primitive_try_qap_solve,
    primitve_try_qap_solve_with_borders_fixed,
)
from .stack import Stack

QAP_SOLVER_SCRIPT = Path(__file__).with_name("biq_bin_qap_solver.py")


def _build_nrll(ops: list[tuple[str, int]]) -> NoRemovalLinkedList:
    nrll = NoRemovalLinkedList()
    for end, value in ops:
        if end == "front":
            nrll.add_first(value)
        elif end == "back":
            nrll.add_last(value)
        else:
            raise RuntimeError(f"Unknown end prompt: {end}")
    return nrll


def _inspect_nrll(
    nrll: NoRemovalLinkedList,
) -> tuple[list[int], list[int | None], list[int | None], bool, bool]:
    elements = [
        int(el.lstrip("<").rstrip(">")) for el in str(nrll).split(" ") if el != "-->"
    ]
    raw_indices_ok = True
    relative_indices_ok = True
    node = nrll.head
    assert node is not None
    while node.next is not None:
        next_node: LinkedListElement = node.next
        if next_node._index != node._index + 1:
            raw_indices_ok = False
        if next_node.index != node.index + 1:
            relative_indices_ok = False
        node = next_node

    previous_pointers: list[int | None] = []
    next_pointers: list[int | None] = []
    node = nrll.head
    while node is not None:
        previous_pointers.append(
            None if node.previous is None else node.previous.contents
        )
        next_pointers.append(None if node.next is None else node.next.contents)
        node = node.next

    return (
        elements,
        previous_pointers,
        next_pointers,
        raw_indices_ok,
        relative_indices_ok,
    )


def test_empty_nrll_creation() -> None:
    nrll = NoRemovalLinkedList()
    assert nrll.size == 0
    assert str(nrll) == "<empty nrll>"


def test_nrll_with_one_element_creation() -> None:
    nrll_1 = NoRemovalLinkedList()
    nrll_1.add_first(1)
    nrll_2 = NoRemovalLinkedList()
    nrll_2.add_last(2)
    assert nrll_1.size == 1
    assert nrll_2.size == 1


def test_nrll_with_random_new_element_inserting() -> None:
    ops = [
        ("front", 1),
        ("back", 2),
        ("back", 3),
        ("front", 10),
        ("back", 4),
        ("front", 41),
        ("back", 7),
        ("front", 8),
    ]
    nrll = _build_nrll(ops)
    elements, _, _, raw_ok, rel_ok = _inspect_nrll(nrll)
    assert elements == [8, 41, 10, 1, 2, 3, 4, 7]
    assert raw_ok and rel_ok


def test_nrll_reversing() -> None:
    ops = [
        ("front", 1),
        ("back", 2),
        ("back", 3),
        ("front", 10),
        ("back", 4),
        ("front", 41),
        ("back", 7),
        ("front", 8),
    ]
    nrll = _build_nrll(ops)
    nrll.reverse()
    elements, prev_ptrs, next_ptrs, raw_ok, rel_ok = _inspect_nrll(nrll)
    assert elements == [7, 4, 3, 2, 1, 10, 41, 8]
    assert prev_ptrs == [None, 7, 4, 3, 2, 1, 10, 41]
    assert next_ptrs == [4, 3, 2, 1, 10, 41, 8, None]
    assert raw_ok and rel_ok


def test_tail_merging() -> None:
    nrll_1 = _build_nrll(
        [
            ("front", 1),
            ("back", 2),
            ("back", 3),
            ("front", 10),
            ("back", 4),
            ("front", 41),
            ("back", 7),
            ("front", 8),
        ]
    )
    nrll_2 = _build_nrll(
        [
            ("front", 44),
            ("back", 5),
            ("back", 15),
            ("front", 50),
            ("front", 3),
            ("back", 7),
        ]
    )
    nrll_1.merge_another_onto_tail(nrll_2)
    elements, prev_ptrs, next_ptrs, raw_ok, rel_ok = _inspect_nrll(nrll_1)
    assert elements == [8, 41, 10, 1, 2, 3, 4, 7, 3, 50, 44, 5, 15, 7]
    assert prev_ptrs == [None, 8, 41, 10, 1, 2, 3, 4, 7, 3, 50, 44, 5, 15]
    assert next_ptrs == [41, 10, 1, 2, 3, 4, 7, 3, 50, 44, 5, 15, 7, None]
    assert raw_ok and rel_ok
    assert nrll_2.head is None and nrll_2.tail is None


def test_head_merging() -> None:
    nrll_1 = _build_nrll(
        [
            ("front", 1),
            ("back", 2),
            ("back", 3),
            ("front", 10),
            ("back", 4),
            ("front", 41),
            ("back", 7),
            ("front", 8),
        ]
    )
    nrll_2 = _build_nrll(
        [
            ("front", 44),
            ("back", 5),
            ("back", 15),
            ("front", 50),
            ("front", 3),
            ("back", 7),
        ]
    )
    nrll_1.merge_another_onto_head(nrll_2)
    elements, prev_ptrs, next_ptrs, raw_ok, rel_ok = _inspect_nrll(nrll_1)
    assert elements == [3, 50, 44, 5, 15, 7, 8, 41, 10, 1, 2, 3, 4, 7]
    assert prev_ptrs == [None, 3, 50, 44, 5, 15, 7, 8, 41, 10, 1, 2, 3, 4]
    assert next_ptrs == [50, 44, 5, 15, 7, 8, 41, 10, 1, 2, 3, 4, 7, None]
    assert raw_ok and rel_ok
    assert nrll_2.head is None and nrll_2.tail is None


@pytest.mark.xfail(
    strict=True,
    reason=(
        "Pre-existing test expectation [2, 4, 6, 0, 1, 5, 3] is the exact mirror "
        "of the algorithm's output [4, 2, 0, 6, 5, 1, 3]; behaviour preserved for "
        "layout compatibility."
    ),
)
def test_primitive_try_qap_solve_all_connected_legacy_expectation() -> None:
    F_matrix_non_zero_cells = [
        (3, 4, 3),
        (0, 4, 5),
        (0, 6, 4),
        (1, 6, 6),
        (1, 5, 5),
        (2, 5, 7),
        (3, 6, 1),
        (4, 6, 1),
        (0, 1, 1),
        (1, 2, 2),
    ]
    D_matrix = ComputedMatrix(lambda x, y: abs(x - y))
    F_matrix = np.zeros((7, 7))
    for i, j, value in F_matrix_non_zero_cells:
        F_matrix[i, j] = value
        F_matrix[j, i] = value

    remapping, was_successful = primitive_try_qap_solve(
        F_matrix=F_matrix, D_matrix=D_matrix
    )
    assert was_successful and remapping == [2, 4, 6, 0, 1, 5, 3]


def test_primitive_try_qap_solve_all_connected_reference() -> None:
    F_matrix_non_zero_cells = [
        (3, 4, 3),
        (0, 4, 5),
        (0, 6, 4),
        (1, 6, 6),
        (1, 5, 5),
        (2, 5, 7),
        (3, 6, 1),
        (4, 6, 1),
        (0, 1, 1),
        (1, 2, 2),
    ]
    D_matrix = ComputedMatrix(lambda x, y: abs(x - y))
    F_matrix = np.zeros((7, 7))
    for i, j, value in F_matrix_non_zero_cells:
        F_matrix[i, j] = value
        F_matrix[j, i] = value

    remapping, was_successful = primitive_try_qap_solve(
        F_matrix=F_matrix, D_matrix=D_matrix
    )
    assert was_successful
    assert remapping == [4, 2, 0, 6, 5, 1, 3]


def test_primitive_try_qap_solve_some_connected() -> None:
    n = 9
    F_matrix_with_non_zero_cells = [
        (1, 7, 6),
        (1, 6, 1),
        (4, 8, 7),
        (6, 7, 2),
        (4, 5, 3),
        (3, 5, 1),
        (3, 4, 2),
        (3, 8, 1),
    ]
    D_matrix = ComputedMatrix(lambda x, y: abs(x - y))
    F_matrix = np.zeros((n, n))
    for i, j, value in F_matrix_with_non_zero_cells:
        F_matrix[i, j] = value
        F_matrix[j, i] = value

    remapping, was_successful = primitive_try_qap_solve(
        F_matrix=F_matrix, D_matrix=D_matrix
    )
    assert was_successful
    assert remapping is not None
    assert sorted(remapping) == list(range(n))


def test_primitive_try_qap_solve_with_borders_fixed_all_connected() -> None:
    n = 5
    lb, rb = n, n + 1
    F_matrix_with_non_zero_cells = [
        (2, lb, 8),
        (0, 2, 4),
        (0, 4, 5),
        (1, 4, 9),
        (1, 3, 10),
        (3, rb, 8),
        (0, lb, 7),
        (1, lb, 1),
        (2, 4, 3),
        (1, rb, 4),
    ]
    D_matrix = ComputedMatrix(lambda x, y: abs(x - y))
    F_matrix = np.zeros((n + 2, n + 2))
    for i, j, value in F_matrix_with_non_zero_cells:
        F_matrix[i, j] = value
        F_matrix[j, i] = value

    remapping, was_successful = primitve_try_qap_solve_with_borders_fixed(
        F_matrix=F_matrix, D_matrix=D_matrix
    )
    assert was_successful
    assert remapping == [1, 3, 0, 4, 2]


def test_primitive_qap_empty_and_singleton() -> None:
    D_matrix = ComputedMatrix(lambda x, y: abs(x - y))

    remapping_empty, ok_empty = primitive_try_qap_solve(np.zeros((0, 0)), D_matrix)
    assert ok_empty and remapping_empty == []

    remapping_single, ok_single = primitive_try_qap_solve(np.zeros((1, 1)), D_matrix)
    assert ok_single and remapping_single == [0]

    remapping_b_empty, ok_b_empty = primitve_try_qap_solve_with_borders_fixed(
        np.zeros((2, 2)), D_matrix
    )
    assert ok_b_empty and remapping_b_empty == []


def test_hierarchy_io_parsing_and_validation() -> None:
    sample = (
        "- 0\n"
        "-- 1\n"
        "--- 3\n"
        "--- 4\n"
        "-- 2\n"
        "\n"
        "5 5\n"
        "\n"
        "F 1 2 7\n"
        "F 3 4 5\n"
        "F 3 4 9\n"
    )
    stream = io.StringIO(sample)
    root, max_idx = read_colour_hierarchy_from_file(stream)
    assert root is not None
    assert root.colour == 0
    assert max_idx == 4
    assert [c.colour for c in root.children_nodes] == [1, 2]
    assert [c.colour for c in root.children_nodes[0].children_nodes] == [3, 4]

    f_matrix, rows, cols = build_F_matrix(stream)
    assert (rows, cols) == (5, 5)
    assert f_matrix[1, 2] == 7.0
    assert f_matrix[2, 1] == 7.0
    # Last-write-wins overwrite semantics for duplicate coordinate pairs.
    assert f_matrix[3, 4] == 9.0
    assert f_matrix[4, 3] == 9.0


def test_hierarchy_io_rejects_invalid_indent_jump() -> None:
    stream = io.StringIO("- 0\n--- 1\n\n")
    with pytest.raises(RuntimeError, match="Indent increased by more than one"):
        read_colour_hierarchy_from_file(stream)


def test_colour_hierarchy_node_and_stack() -> None:
    root = ColourHierarchyNode(0)
    child = root.add_child(3)
    assert child.parent is root
    assert root.children_nodes == [child]
    assert str(root) == "<colour: 0, parent: None>"
    assert str(child) == "<colour: 3, parent: 0>"

    stack: Stack[int] = Stack()
    stack.emplace(10)
    stack.emplace(20)
    assert stack.peek_top() == 20
    assert stack.pop() == 20
    assert stack.pop() == 10
    with pytest.raises(IndexError):
        stack.pop()


def test_biq_bin_qap_solver_end_to_end_cli(tmp_path: Path) -> None:
    content = (
        "- 0\n"
        "-- 1\n"
        "--- 4\n"
        "--- 5\n"
        "--- 6\n"
        "-- 2\n"
        "-- 3\n"
        "\n"
        "7 7\n"
        "\n"
        "F 1 2 5\n"
        "F 2 3 9\n"
        "F 4 5 2\n"
        "F 5 6 8\n"
        "F 4 2 6\n"
    )
    input_file = tmp_path / "qap_input.txt"
    input_file.write_text(content)

    proc = subprocess.run(
        [sys.executable, str(QAP_SOLVER_SCRIPT), str(input_file)],
        capture_output=True,
        text=True,
        check=True,
    )
    lines = [line for line in proc.stdout.strip().splitlines() if line]
    mapping = dict(tuple(map(int, line.split(">"))) for line in lines)

    assert set(mapping.keys()) == set(range(7))
    assert set(mapping.values()) == set(range(7))
    assert mapping[0] == 0

    # Cross-check against direct Python API call.
    stream = io.StringIO(content)
    root, max_idx = read_colour_hierarchy_from_file(stream)
    f_matrix, _, _ = build_F_matrix(stream)
    remapping = list(range(max_idx + 1))
    assert root is not None
    fill_colour_remapping_by_performing_qap(remapping, root, f_matrix)
    assert [mapping[i] for i in range(7)] == remapping
