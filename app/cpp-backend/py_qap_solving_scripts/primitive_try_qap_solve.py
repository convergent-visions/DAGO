"""Greedy list heuristic standing in for an exact QAP solver.

The backend never solves the quadratic assignment problem exactly. It sorts the
non-zero flow cells by weight and glues the corresponding groups into chains,
which is what these two functions do.
"""

from __future__ import annotations

from numbers import Number
from typing import Any

import numpy as np

try:
    from .computed_matrix import ComputedMatrix
except ImportError:
    from computed_matrix import ComputedMatrix


class LinkedListElement:
    """One node inside a :class:`NoRemovalLinkedList`."""

    __slots__ = ("_index", "contents", "list_ref", "next", "previous")

    def __init__(
        self,
        i: int,
        list_ref: NoRemovalLinkedList,
        contents: Any,
        previous_element: LinkedListElement | None = None,
        next_element: LinkedListElement | None = None,
    ) -> None:
        self._index = i
        self.list_ref = list_ref
        self.contents = contents
        self.previous: LinkedListElement | None = previous_element
        self.next: LinkedListElement | None = next_element
        if self.previous is not None:
            self.previous.next = self
        if self.next is not None:
            self.next.previous = self

    @property
    def index(self) -> int:
        return self._index - self.list_ref.head_offset

    def __str__(self) -> str:
        return f"<{self.contents}>"

    def __repr__(self) -> str:
        return self.__str__()


class NoRemovalLinkedList:
    """Doubly linked chain supporting O(1) end insertions and O(k) reversals/merges.

    Note:
        ``contents_map`` only records elements inserted directly via
        ``add_first`` or ``add_last``; merges intentionally leave it untouched
        to preserve the exact historical heuristic ordering.
    """

    __slots__ = ("contents_map", "head", "head_offset", "tail")

    def __init__(self) -> None:
        self.contents_map: dict[int, LinkedListElement] = {}
        self.head_offset = 0
        self.head: LinkedListElement | None = None
        self.tail: LinkedListElement | None = None

    @property
    def size(self) -> int:
        if self.head is None or self.tail is None:
            return 0
        return self.tail.index - self.head.index + 1

    def reverse(self) -> None:
        if self.head is None or self.tail is None:
            return

        previous_el: LinkedListElement | None = None
        current_el: LinkedListElement | None = self.head
        previous_head = self.head
        previous_tail = self.tail

        while current_el is not None:
            next_el = current_el.next
            current_el._index *= -1
            current_el.next = previous_el
            current_el.previous = next_el

            previous_el = current_el
            current_el = next_el

        self.head = previous_tail
        self.tail = previous_head
        self.head_offset = self.head._index

    def add_first(self, contents: Any) -> None:
        if self.head is None:
            self.head = LinkedListElement(self.head_offset, self, contents)
            self.tail = self.head
            self.contents_map[contents] = self.head
            return

        self.head_offset -= 1
        previous_head = self.head
        self.head = LinkedListElement(
            self.head_offset, self, contents, next_element=previous_head
        )
        self.contents_map[contents] = self.head

    def add_last(self, contents: Any) -> None:
        if self.head is None or self.tail is None:
            self.head = LinkedListElement(self.head_offset, self, contents)
            self.tail = self.head
            self.contents_map[contents] = self.tail
            return

        previous_tail = self.tail
        self.tail = LinkedListElement(
            previous_tail._index + 1, self, contents, previous_element=previous_tail
        )
        self.contents_map[contents] = self.tail

    def merge_another_onto_tail(self, other_linked_list: NoRemovalLinkedList) -> None:
        if other_linked_list.head is None:
            return
        if self.head is None or self.tail is None:
            self.head = other_linked_list.head
            self.tail = other_linked_list.tail
            self.head_offset = other_linked_list.head_offset
            node = self.head
            while node is not None:
                node.list_ref = self
                node = node.next
        else:
            other_size = other_linked_list.size
            other_head = other_linked_list.head
            self.tail.next = other_head
            other_head.previous = self.tail
            index = self.tail._index
            self.tail = other_linked_list.tail

            node = other_head
            steps = 0
            while node is not None:
                index += 1
                node._index = index
                node.list_ref = self
                node = node.next
                steps += 1
                if steps == 2 * other_size:
                    raise RuntimeError("Cycle detected while reindexing a merged chain")

        other_linked_list.head = None
        other_linked_list.tail = None

    def merge_another_onto_head(self, other_linked_list: NoRemovalLinkedList) -> None:
        if other_linked_list.head is None or other_linked_list.tail is None:
            return
        if self.head is None:
            self.head = other_linked_list.head
            self.tail = other_linked_list.tail
            self.head_offset = other_linked_list.head_offset
            node = self.tail
            while node is not None:
                node.list_ref = self
                node = node.previous
        else:
            other_tail = other_linked_list.tail
            self.head.previous = other_tail
            other_tail.next = self.head
            self.head = other_linked_list.head

            node = other_tail
            while node is not None:
                self.head_offset -= 1
                node._index = self.head_offset
                node.list_ref = self
                node = node.previous

        other_linked_list.head = None
        other_linked_list.tail = None

    def __str__(self) -> str:
        if self.head is None:
            return "<empty nrll>"
        parts: list[str] = []
        node: LinkedListElement | None = self.head
        while node is not None:
            parts.append(str(node))
            node = node.next
        return " --> ".join(parts)

    def __repr__(self) -> str:
        return self.__str__()


def find_parent(x: int, parent_map: list[int]) -> int:
    """Finds the disjoint-set root of ``x`` with path compression."""
    root = x
    while parent_map[root] != root:
        root = parent_map[root]

    while parent_map[x] != root:
        next_parent = parent_map[x]
        parent_map[x] = root
        x = next_parent

    return root


def union(x: int, y: int, parent_map: list[int], rank_map: list[int]) -> None:
    """Merges the disjoint sets containing ``x`` and ``y`` by rank."""
    px = find_parent(x, parent_map)
    py = find_parent(y, parent_map)

    if px == py:
        return

    if rank_map[px] == rank_map[py]:
        rank_map[px] += 1
        parent_map[py] = px
    elif rank_map[px] > rank_map[py]:
        parent_map[py] = px
    else:
        parent_map[px] = py


def _extract_sorted_nonzero_flows(
    F_matrix: np.ndarray,
) -> list[tuple[int, int, Number]]:
    """Returns upper-triangular non-zero cells sorted by descending weight.

    Preserves row-major ``(i, j)`` order on ties via Python's stable sort.
    """
    rows, cols = np.nonzero(np.triu(F_matrix, k=1))
    if len(rows) == 0:
        return []
    values = F_matrix[rows, cols]
    cells: list[tuple[int, int, Number]] = [
        (int(i), int(j), val) for i, j, val in zip(rows, cols, values, strict=True)
    ]
    cells.sort(key=lambda cell: -cell[2])
    return cells


def _attach_unmapped_node(
    node_id: int,
    chain: NoRemovalLinkedList,
    F_matrix: np.ndarray,
    mapped_elements: list[LinkedListElement | None],
) -> None:
    """Appends or prepends ``node_id`` to ``chain`` at whichever end costs less."""
    head_cost = 0
    tail_cost = 0
    chain_size = chain.size
    for existing_id, existing_node in chain.contents_map.items():
        flow = F_matrix[node_id, existing_id]
        if flow != 0:
            index_c = existing_node.index
            head_cost += (index_c + 1) * flow
            tail_cost += (chain_size - index_c) * flow

    if head_cost < tail_cost:
        chain.add_first(node_id)
        mapped_elements[node_id] = chain.head
    else:
        chain.add_last(node_id)
        mapped_elements[node_id] = chain.tail


def _merge_two_chains(
    nrll_i: NoRemovalLinkedList,
    nrll_j: NoRemovalLinkedList,
    F_matrix: np.ndarray,
    *,
    head_on_first_pair: bool,
) -> None:
    """Evaluates all four join orientations in one pass and merges the chains.

    Computes the reversed-``nrll_j`` indices algebraically (``size_j - 1 - index_x``)
    so ``nrll_j`` is only reversed in place when a reversed orientation actually wins.
    """
    size_i = nrll_i.size
    size_j = nrll_j.size
    cum_sum_1 = 0
    cum_sum_2 = 0
    cum_sum_3 = 0
    cum_sum_4 = 0

    items_i = [(c, node_c.index) for c, node_c in nrll_i.contents_map.items()]
    for x, node_x in nrll_j.contents_map.items():
        index_x = node_x.index
        rev_index_x = size_j - 1 - index_x
        row_x = F_matrix[x]
        for c, index_c in items_i:
            flow = row_x[c]
            if flow != 0:
                weight = int(flow)
                cum_sum_1 += (size_j - index_x + index_c) * weight
                cum_sum_2 += (size_i - index_c + index_x) * weight
                cum_sum_3 += (size_j - rev_index_x + index_c) * weight
                cum_sum_4 += (size_i - index_c + rev_index_x) * weight

    cum_sum_min = min(cum_sum_1, cum_sum_2, cum_sum_3, cum_sum_4)
    if cum_sum_min not in (cum_sum_1, cum_sum_2):
        nrll_j.reverse()

    # NOTE: the free variant tests (cum_sum_1, cum_sum_3) while the bordered
    # variant tests (cum_sum_2, cum_sum_3). The two disagree on which side
    # wins, which is why they mirror each other's output. Both are preserved
    # so existing layouts remain identical.
    head_winning_sums = (
        (cum_sum_1, cum_sum_3) if head_on_first_pair else (cum_sum_2, cum_sum_3)
    )
    if cum_sum_min in head_winning_sums:
        nrll_i.merge_another_onto_head(nrll_j)
    else:
        nrll_i.merge_another_onto_tail(nrll_j)


def _connect_free_pair(
    i: int,
    j: int,
    F_matrix: np.ndarray,
    mapped_elements: list[LinkedListElement | None],
    parent: list[int],
    rank: list[int],
    *,
    head_on_first_pair: bool,
) -> None:
    """Connects two non-border items ``i`` and ``j`` into a shared chain."""
    elem_i = mapped_elements[i]
    elem_j = mapped_elements[j]

    if elem_i is None and elem_j is None:
        chain = NoRemovalLinkedList()
        chain.add_last(i)
        chain.add_last(j)
        mapped_elements[i] = chain.head
        mapped_elements[j] = chain.tail
        union(i, j, parent_map=parent, rank_map=rank)
    elif elem_i is not None and elem_j is None:
        _attach_unmapped_node(j, elem_i.list_ref, F_matrix, mapped_elements)
        union(i, j, parent_map=parent, rank_map=rank)
    elif elem_i is None and elem_j is not None:
        _attach_unmapped_node(i, elem_j.list_ref, F_matrix, mapped_elements)
        union(j, i, parent_map=parent, rank_map=rank)
    elif find_parent(i, parent) != find_parent(j, parent):
        assert elem_i is not None and elem_j is not None
        _merge_two_chains(
            elem_i.list_ref,
            elem_j.list_ref,
            F_matrix,
            head_on_first_pair=head_on_first_pair,
        )
        union(i, j, parent_map=parent, rank_map=rank)


def _write_chain_to_remapping(
    chain: NoRemovalLinkedList,
    remapping: list[int],
    counter: int,
    *,
    skip_ids: tuple[int, ...] = (),
) -> int:
    """Assigns sequential positions in ``remapping`` for each node in ``chain``."""
    node = chain.head
    while node is not None:
        node_index: int = node.contents
        if node_index not in skip_ids:
            remapping[node_index] = counter
            counter += 1
        node = node.next
    return counter


def _collect_remaining_items(
    n: int,
    mapped_elements: list[LinkedListElement | None],
    parent: list[int],
    explored_parents: set[int],
    remapping: list[int],
    counter: int,
) -> int:
    """Places unattached singletons and unvisited chains in index order."""
    for i in range(n):
        mapped_element_i = mapped_elements[i]
        if mapped_element_i is None:
            remapping[i] = counter
            counter += 1
            continue

        pi = find_parent(i, parent)
        if pi in explored_parents:
            continue

        explored_parents.add(pi)
        counter = _write_chain_to_remapping(
            mapped_element_i.list_ref, remapping, counter
        )
    return counter


def primitive_try_qap_solve(
    F_matrix: np.ndarray, D_matrix: ComputedMatrix
) -> tuple[list[int] | None, bool]:
    """Orders a node's children when both ends of the row are free.

    Sorts the non-zero cells of ``F_matrix`` by descending weight and glues the
    groups they connect into chains, so that heavily connected groups end up
    adjacent.

    Args:
        F_matrix (np.ndarray): Symmetric flow matrix; ``F[i, j]`` is the number
            of edges between group ``i`` and group ``j``.
        D_matrix (ComputedMatrix): The distance matrix. Never read: the cost
            formulas below assume ``D[k, l] = |k - l|`` directly.

    Returns:
        tuple[list[int] | None, bool]: The new position of each group, and
            whether the heuristic succeeded. The flag is currently always
            ``True``.
    """
    n = F_matrix.shape[0]
    non_zero_F_cells = _extract_sorted_nonzero_flows(F_matrix)

    parent: list[int] = list(range(n))
    rank: list[int] = [1] * n
    mapped_elements: list[LinkedListElement | None] = [None] * n

    for i, j, _ in non_zero_F_cells:
        _connect_free_pair(
            i, j, F_matrix, mapped_elements, parent, rank, head_on_first_pair=True
        )

    remapping: list[int] = [0] * n
    _collect_remaining_items(n, mapped_elements, parent, set(), remapping, 0)
    return remapping, True


def primitve_try_qap_solve_with_borders_fixed(
    F_matrix: np.ndarray, D_matrix: ComputedMatrix
) -> tuple[list[int] | None, bool]:
    """Orders a node's children between two fixed border groups.

    Sorts the non-zero cells of ``F_matrix`` by descending weight and glues the
    groups they connect into chains, so that heavily connected groups end up
    adjacent.

    Args:
        F_matrix (np.ndarray): Symmetric flow matrix; ``F[i, j]`` is the number
            of edges between group ``i`` and group ``j``.
            The last two rows and columns are the artificial left and right
            border groups, which stay at the ends of the result.
        D_matrix (ComputedMatrix): The distance matrix. Never read: the cost
            formulas below assume ``D[k, l] = |k - l|`` directly.

    Returns:
        tuple[list[int] | None, bool]: The new position of each group, and
            whether the heuristic succeeded. The flag is currently always
            ``True``.
    """
    n = F_matrix.shape[0] - 2
    lb, rb = n, n + 1

    non_zero_F_cells = _extract_sorted_nonzero_flows(F_matrix)
    parent: list[int] = list(range(n + 2))
    rank: list[int] = [1] * (n + 2)
    mapped_elements: list[LinkedListElement | None] = [None] * (n + 2)

    nrll_lb = NoRemovalLinkedList()
    nrll_lb.add_first(lb)
    mapped_elements[lb] = nrll_lb.head

    nrll_rb = NoRemovalLinkedList()
    nrll_rb.add_last(rb)
    mapped_elements[rb] = nrll_rb.head

    for i, j, _ in non_zero_F_cells:
        pi = find_parent(i, parent_map=parent)
        pj = find_parent(j, parent_map=parent)
        plb = find_parent(lb, parent_map=parent)
        prb = find_parent(rb, parent_map=parent)

        if (pi == plb and pj == prb) or (pi == prb and pj == plb) or (pi == pj):
            continue

        # Ensure `i` holds the border chain when exactly one endpoint is a border.
        if pj in (plb, prb):
            i, j, pi, pj = j, i, pj, pi

        if pi == plb:
            elem_j = mapped_elements[j]
            if elem_j is None:
                nrll_lb.add_last(j)
                mapped_elements[j] = nrll_lb.tail
            else:
                nrll_j = elem_j.list_ref
                assert nrll_j.head is not None and nrll_j.tail is not None
                head_j_index = nrll_j.head.index
                tail_j_index = nrll_j.tail.index
                j_index = elem_j.index

                if tail_j_index - j_index < j_index - head_j_index:
                    nrll_j.reverse()

                nrll_lb.merge_another_onto_tail(nrll_j)

            union(i, j, parent_map=parent, rank_map=rank)

        elif pi == prb:
            elem_j = mapped_elements[j]
            if elem_j is None:
                nrll_rb.add_first(j)
                # NOTE: Pre-existing quirk assigns nrll_lb.head instead of
                # nrll_rb.head; preserved to keep layout output identical.
                mapped_elements[j] = nrll_lb.head
            else:
                nrll_j = elem_j.list_ref
                assert nrll_j.head is not None and nrll_j.tail is not None
                head_j_index = nrll_j.head.index
                tail_j_index = nrll_j.tail.index
                j_index = elem_j.index

                # NOTE: Pre-existing quirk compares against (tail - head)
                # instead of (tail - j); preserved for layout compatibility.
                if j_index - head_j_index < tail_j_index - head_j_index:
                    nrll_j.reverse()

                nrll_rb.merge_another_onto_head(nrll_j)

            union(i, j, parent_map=parent, rank_map=rank)

        else:
            _connect_free_pair(
                i, j, F_matrix, mapped_elements, parent, rank, head_on_first_pair=False
            )

    plb = find_parent(lb, parent_map=parent)
    prb = find_parent(rb, parent_map=parent)
    explored_parents: set[int] = {plb, prb}
    remapping: list[int] = [0] * n
    border_ids = (lb, rb)

    counter = _write_chain_to_remapping(nrll_lb, remapping, 0, skip_ids=border_ids)
    counter = _collect_remaining_items(
        n, mapped_elements, parent, explored_parents, remapping, counter
    )
    _write_chain_to_remapping(nrll_rb, remapping, counter, skip_ids=border_ids)
    return remapping, True
