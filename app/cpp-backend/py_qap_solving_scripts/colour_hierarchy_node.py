"""The colour hierarchy tree that the QAP step reorders."""

from __future__ import annotations


class ColourHierarchyNode:
    """One colour in the hierarchy the layout service sends to the solver.

    The solver reorders the children of each node, so ``children_nodes`` is a
    plain list that callers are expected to sort in place.

    Attributes:
        colour (int): The colour index this node stands for. The solver
            rewrites it when it assigns a new position.
        children_nodes (list[ColourHierarchyNode]): The child colours, in the
            order they were read or last sorted into.
        parent (ColourHierarchyNode | None): The enclosing colour, or ``None``
            for the root.
    """

    __slots__ = ("children_nodes", "colour", "parent")

    def __init__(self, colour: int, parent: ColourHierarchyNode | None = None) -> None:
        self.colour: int = colour
        self.children_nodes: list[ColourHierarchyNode] = []
        self.parent: ColourHierarchyNode | None = parent

    def add_child(self, child_colour: int) -> ColourHierarchyNode:
        """Appends a child colour and returns the node created for it.

        Args:
            child_colour (int): The colour index of the new child.

        Returns:
            ColourHierarchyNode: The newly appended child, also reachable as
                ``children_nodes[-1]``.
        """
        child = ColourHierarchyNode(child_colour, parent=self)
        self.children_nodes.append(child)
        return child

    def __str__(self) -> str:
        parent_colour = None if self.parent is None else self.parent.colour
        return f"<colour: {self.colour}, parent: {parent_colour}>"

    def __repr__(self) -> str:
        return self.__str__()
