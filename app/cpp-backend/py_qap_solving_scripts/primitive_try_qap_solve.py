"""Greedy list heuristic standing in for an exact QAP solver.

The backend never solves the quadratic assignment problem exactly. It sorts the
non-zero flow cells by weight and glues the corresponding groups into chains,
which is what these two functions do.
"""

from numbers import Number
from typing import Any

import numpy as np

try:
    from .computed_matrix import ComputedMatrix
except ImportError:
    from computed_matrix import ComputedMatrix


class LinkedListElement:
    def __init__(
        self, i: int, list_ref, contents: Any, previous_element=None, next_element=None
    ):
        self._index = i
        self.list_ref = list_ref
        self.contents = contents
        self.previous: LinkedListElement = previous_element
        self.next: LinkedListElement = next_element
        if self.previous is not None:
            self.previous.next = self
        if self.next is not None:
            self.next.previous = self

    @property
    def index(self) -> int:
        return self._index - self.list_ref.head_offset

    def __str__(self):
        return f"<{self.contents}>"

    def __repr__(self):
        return self.__str__()


class NoRemovalLinkedList:
    def __init__(self):
        self.contents_map: dict[int, LinkedListElement] = {}
        self.head_offset = 0
        self.head: LinkedListElement | None = None
        self.tail: LinkedListElement | None = None

    @property
    def size(self) -> int:
        if self.head is None:
            return 0
        return self.tail.index - self.head.index + 1

    def reverse(self) -> None:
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
        if self.head is None:
            self.head = LinkedListElement(self.head_offset, self, contents)
            self.tail = self.head
            self.contents_map[contents] = self.tail
            return

        previous_tail = self.tail
        self.tail = LinkedListElement(
            previous_tail._index + 1, self, contents, previous_element=previous_tail
        )
        self.contents_map[contents] = self.tail

    def merge_another_onto_tail(self, other_linked_list: "NoRemovalLinkedList") -> None:
        if other_linked_list.head is None:
            return
        if self.head is None:
            self.head = other_linked_list.head
            self.tail = other_linked_list.tail
            self.head_offset = other_linked_list.head_offset
        else:
            other_size = other_linked_list.size
            other_head = other_linked_list.head
            self.tail.next = other_head
            other_head.previous = self.tail
            index = self.tail._index
            self.tail = other_linked_list.tail

            node = other_head
            j = 0
            while node is not None:
                index += 1
                node._index = index
                node = node.next
                j += 1
                if j == 2 * other_size:
                    raise RuntimeError("Cycle detected while reindexing a merged chain")

        node = other_linked_list.head
        while node is not None:
            node.list_ref = self
            node = node.next

        other_linked_list.head = None
        other_linked_list.tail = None

    def merge_another_onto_head(self, other_linked_list: "NoRemovalLinkedList") -> None:
        if other_linked_list.head is None:
            return
        if self.head is None:
            self.head = other_linked_list.head
            self.tail = other_linked_list.tail
            self.head_offset = other_linked_list.head_offset
        else:
            other_tail = other_linked_list.tail
            self.head.previous = other_tail
            other_tail.next = self.head
            self.head = other_linked_list.head

            node = other_tail
            while node is not None:
                self.head_offset -= 1
                node._index = self.head_offset
                node = node.previous

        node = other_linked_list.tail
        while node is not None:
            node.list_ref = self
            node = node.previous

        other_linked_list.head = None
        other_linked_list.tail = None

    def __str__(self):
        if self.head is None:
            return "<empty nrll>"
        node = self.head
        str_repr = ""
        while node is not None:
            str_repr = str_repr + str(node)
            node = node.next
            if node is not None:
                str_repr = str_repr + " --> "

        return str_repr

    def __repr__(self):
        return self.__str__()


def find_parent(x: int, parent_map: list[int]) -> int:
    r = x
    while parent_map[r] != r:
        r = parent_map[r]

    while parent_map[x] != r:
        iter_parent = parent_map[x]
        parent_map[x] = r
        x = iter_parent

    return r


def union(x: int, y: int, parent_map: list[int], rank_map: list[int]) -> None:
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
    non_zero_F_cells: list[tuple[int, int, Number]] = []
    for i in range(n):
        for j in range(i + 1, n):
            if F_matrix[i, j] != 0:
                non_zero_F_cells.append((i, j, F_matrix[i, j]))

    non_zero_F_cells.sort(key=lambda x: -x[-1])
    no_removal_ll_sets: set[NoRemovalLinkedList] = set()
    parent: list[int] = list(range(n))
    rank: list[int] = [1 for _ in range(n)]
    mapped_elements: list[LinkedListElement | None] = [None for _ in range(n)]

    for i, j, _ in non_zero_F_cells:
        in_nrll_sets_i = mapped_elements[i] is not None
        in_nrll_sets_j = mapped_elements[j] is not None

        if not in_nrll_sets_i and not in_nrll_sets_j:
            nrll_ij = NoRemovalLinkedList()
            nrll_ij.add_last(i)
            nrll_ij.add_last(j)
            mapped_elements[i] = nrll_ij.head
            mapped_elements[j] = nrll_ij.tail
            no_removal_ll_sets.add(nrll_ij)
            union(i, j, parent_map=parent, rank_map=rank)

        elif (in_nrll_sets_i and not in_nrll_sets_j) or (
            not in_nrll_sets_i and in_nrll_sets_j
        ):
            if not in_nrll_sets_i:
                i, j = j, i
            nrll_i: NoRemovalLinkedList = mapped_elements[i].list_ref

            cum_sum_for_add_as_head = 0
            cum_sum_for_add_as_tail = 0
            nrll_i_size = nrll_i.size
            for c, node_c in nrll_i.contents_map.items():
                index_c = node_c.index
                if F_matrix[j, c] != 0:
                    cum_sum_for_add_as_head += (index_c + 1) * F_matrix[j, c]
                    cum_sum_for_add_as_tail += (nrll_i_size - index_c) * F_matrix[j, c]

            if cum_sum_for_add_as_head < cum_sum_for_add_as_tail:
                nrll_i.add_first(j)
                mapped_elements[j] = nrll_i.head
            else:
                nrll_i.add_last(j)
                mapped_elements[j] = nrll_i.tail

            union(i, j, parent_map=parent, rank_map=rank)

        # Alternatively: mapped_elements[i].list_ref is mapped_elements[j].list_ref
        elif find_parent(i, parent) != find_parent(j, parent):
            nrll_i: NoRemovalLinkedList = mapped_elements[i].list_ref
            nrll_j: NoRemovalLinkedList = mapped_elements[j].list_ref
            size_i = nrll_i.size
            size_j = nrll_j.size
            cum_sum_1 = 0
            cum_sum_2 = 0
            cum_sum_3 = 0
            cum_sum_4 = 0

            for x, node_x in nrll_j.contents_map.items():
                index_x = node_x.index
                for c, node_c in nrll_i.contents_map.items():
                    index_c = node_c.index
                    if F_matrix[x, c] != 0:
                        cum_sum_1 += (size_j - index_x + index_c) * int(F_matrix[x, c])
                        cum_sum_2 += (size_i - index_c + index_x) * int(F_matrix[x, c])

            nrll_j.reverse()
            for x, node_x in nrll_j.contents_map.items():
                index_x = node_x.index
                for c, node_c in nrll_i.contents_map.items():
                    index_c = node_c.index
                    if F_matrix[x, c] != 0:
                        cum_sum_3 += (size_j - index_x + index_c) * int(F_matrix[x, c])
                        cum_sum_4 += (size_i - index_c + index_x) * int(F_matrix[x, c])

            cum_sum_min = min(cum_sum_1, cum_sum_2, cum_sum_3, cum_sum_4)
            if cum_sum_min in (cum_sum_1, cum_sum_2):
                nrll_j.reverse()

            # NOTE: the bordered variant below tests (cum_sum_2, cum_sum_3)
            # here instead. The two disagree on which side wins, which is why
            # these functions mirror each other's output. Changing either one
            # changes the layout, so both are left as they are.
            if cum_sum_min in (cum_sum_1, cum_sum_3):
                nrll_i.merge_another_onto_head(nrll_j)
            else:
                nrll_i.merge_another_onto_tail(nrll_j)

            union(i, j, parent_map=parent, rank_map=rank)

    explored_nrlls_parent: set[int] = set()
    remapping: list[int] = [0 for _ in range(n)]
    counter = 0
    for i in range(n):
        mapped_element_i = mapped_elements[i]
        if mapped_element_i is None:
            remapping[i] = counter
            counter += 1
            continue

        pi = find_parent(i, parent)
        if pi in explored_nrlls_parent:
            continue

        explored_nrlls_parent.add(pi)
        nrll_i = mapped_element_i.list_ref
        node = nrll_i.head
        while node is not None:
            node_index: int = node.contents
            remapping[node_index] = counter
            counter += 1
            node = node.next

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

    non_zero_F_cells: list[tuple[int, int, Number]] = []
    for i in range(n + 2):
        for j in range(i + 1, n + 2):
            if F_matrix[i, j] != 0:
                non_zero_F_cells.append((i, j, F_matrix[i, j]))

    non_zero_F_cells.sort(key=lambda x: -x[-1])
    parent: list[int] = list(range(n + 2))
    rank: list[int] = [1 for _ in range(n + 2)]
    mapped_elements: list[LinkedListElement | None] = [None for _ in range(n + 2)]

    nrll_lb = NoRemovalLinkedList()
    nrll_lb.add_first(lb)
    mapped_elements[lb] = nrll_lb.head

    nrll_rb = NoRemovalLinkedList()
    nrll_rb.add_last(rb)
    mapped_elements[rb] = nrll_rb.head

    all_nrlls: set[NoRemovalLinkedList] = set()
    all_nrlls.add(nrll_lb)
    all_nrlls.add(nrll_rb)

    for i, j, _ in non_zero_F_cells:
        pi = find_parent(i, parent_map=parent)
        pj = find_parent(j, parent_map=parent)
        plb, prb = (
            find_parent(lb, parent_map=parent),
            find_parent(rb, parent_map=parent),
        )

        if (pi == plb and pj == prb) or (pi == prb and pj == plb) or (pi == pj):
            continue

        # We want i to always signify the border nrll if only one denotes border nrll,
        # so we switch values around
        # Here we know that only pj signifies a border set
        if pj in (plb, prb):
            i, j, pi, pj = j, i, pj, pi

        in_nrll_sets_i = mapped_elements[i] is not None
        in_nrll_sets_j = mapped_elements[j] is not None
        if pi == plb:
            if not in_nrll_sets_j:
                nrll_lb.add_last(j)
                mapped_elements[j] = nrll_lb.tail
            else:
                nrll_j: NoRemovalLinkedList = mapped_elements[j].list_ref
                head_j_index = nrll_j.head.index
                tail_j_index = nrll_j.tail.index
                j_index = mapped_elements[j].index

                if tail_j_index - j_index < j_index - head_j_index:
                    nrll_j.reverse()

                nrll_lb.merge_another_onto_tail(nrll_j)

            union(i, j, parent_map=parent, rank_map=rank)

        elif pi == prb:
            if not in_nrll_sets_j:
                nrll_rb.add_first(j)
                mapped_elements[j] = nrll_lb.head
            else:
                nrll_j: NoRemovalLinkedList = mapped_elements[j].list_ref
                head_j_index = nrll_j.head.index
                tail_j_index = nrll_j.tail.index
                j_index = mapped_elements[j].index

                if j_index - head_j_index < tail_j_index - head_j_index:
                    nrll_j.reverse()

                nrll_rb.merge_another_onto_head(nrll_j)

            union(i, j, parent_map=parent, rank_map=rank)

        else:  # Neither is a border nrll so we can behave as we would normally
            if not in_nrll_sets_i and not in_nrll_sets_j:
                nrll_ij = NoRemovalLinkedList()
                nrll_ij.add_last(i)
                nrll_ij.add_last(j)
                mapped_elements[i] = nrll_ij.head
                mapped_elements[j] = nrll_ij.tail
                union(i, j, parent_map=parent, rank_map=rank)

            elif (in_nrll_sets_i and not in_nrll_sets_j) or (
                not in_nrll_sets_i and in_nrll_sets_j
            ):
                if not in_nrll_sets_i:
                    i, j = j, i
                nrll_i: NoRemovalLinkedList = mapped_elements[i].list_ref

                cum_sum_for_add_as_head = 0
                cum_sum_for_add_as_tail = 0
                nrll_i_size = nrll_i.size
                for c, node_c in nrll_i.contents_map.items():
                    index_c = node_c.index
                    if F_matrix[j, c] != 0:
                        cum_sum_for_add_as_head += (index_c + 1) * F_matrix[j, c]
                        cum_sum_for_add_as_tail += (nrll_i_size - index_c) * F_matrix[
                            j, c
                        ]

                if cum_sum_for_add_as_head < cum_sum_for_add_as_tail:
                    nrll_i.add_first(j)
                    mapped_elements[j] = nrll_i.head
                else:
                    nrll_i.add_last(j)
                    mapped_elements[j] = nrll_i.tail

                union(i, j, parent_map=parent, rank_map=rank)

            # Alternatively: mapped_elements[i].list_ref is mapped_elements[j].list_ref
            elif find_parent(i, parent) != find_parent(j, parent):
                nrll_i: NoRemovalLinkedList = mapped_elements[i].list_ref
                nrll_j: NoRemovalLinkedList = mapped_elements[j].list_ref
                size_i = nrll_i.size
                size_j = nrll_j.size
                cum_sum_1 = cum_sum_2 = cum_sum_3 = cum_sum_4 = 0

                for x, node_x in nrll_j.contents_map.items():
                    index_x = node_x.index
                    for c, node_c in nrll_i.contents_map.items():
                        index_c = node_c.index
                        if F_matrix[x, c] != 0:
                            cum_sum_1 += (size_j - index_x + index_c) * int(
                                F_matrix[x, c]
                            )
                            cum_sum_2 += (size_i - index_c + index_x) * int(
                                F_matrix[x, c]
                            )

                nrll_j.reverse()
                for x, node_x in nrll_j.contents_map.items():
                    index_x = node_x.index
                    for c, node_c in nrll_i.contents_map.items():
                        index_c = node_c.index
                        if F_matrix[x, c] != 0:
                            cum_sum_3 += (size_j - index_x + index_c) * int(
                                F_matrix[x, c]
                            )
                            cum_sum_4 += (size_i - index_c + index_x) * int(
                                F_matrix[x, c]
                            )

                cum_sum_min = min(cum_sum_1, cum_sum_2, cum_sum_3, cum_sum_4)
                if cum_sum_min in (cum_sum_1, cum_sum_2):
                    nrll_j.reverse()

                # NOTE: differs from primitive_try_qap_solve on purpose only in
                # the sense that nobody has reconciled them; see the note there.
                if cum_sum_min in (cum_sum_2, cum_sum_3):
                    nrll_i.merge_another_onto_head(nrll_j)
                else:
                    nrll_i.merge_another_onto_tail(nrll_j)

                union(i, j, parent_map=parent, rank_map=rank)

    plb, prb = find_parent(lb, parent_map=parent), find_parent(rb, parent_map=parent)
    explored_nrlls_parent: set[int] = set()
    explored_nrlls_parent.add(plb)
    explored_nrlls_parent.add(prb)
    remapping: list[int] = [0 for _ in range(n)]
    counter = 0

    node_lb = nrll_lb.head
    while node_lb is not None:
        node_index: int = node_lb.contents
        if node_index != lb and node_index != rb:
            remapping[node_index] = counter
            counter += 1

        node_lb = node_lb.next

    for i in range(n):
        mapped_element_i = mapped_elements[i]
        if mapped_element_i is None:
            remapping[i] = counter
            counter += 1
            continue

        pi = find_parent(i, parent)
        if pi in explored_nrlls_parent:
            continue

        explored_nrlls_parent.add(pi)
        nrll_i = mapped_element_i.list_ref
        node = nrll_i.head
        while node is not None:
            node_index: int = node.contents
            remapping[node_index] = counter
            counter += 1
            node = node.next

    node_rb = nrll_rb.head
    while node_rb is not None:
        node_index: int = node_rb.contents
        if node_index != lb and node_index != rb:
            remapping[node_index] = counter
            counter += 1

        node_rb = node_rb.next
    return remapping, True
