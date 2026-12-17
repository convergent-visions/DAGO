"""A minimal LIFO stack, used while parsing the indented colour hierarchy."""

from typing import Generic, TypeVar

ElementT = TypeVar("ElementT")


class Stack(Generic[ElementT]):
    """A last-in, first-out stack backed by a list.

    Note:
        The parser is the only caller, and it never pops an empty stack: an
        underflow means the input hierarchy was malformed, and the resulting
        ``IndexError`` is meant to surface rather than be swallowed.
    """

    __slots__ = ("_elements",)

    def __init__(self) -> None:
        self._elements: list[ElementT] = []

    def emplace(self, new_element: ElementT) -> None:
        """Pushes an element onto the top of the stack."""
        self._elements.append(new_element)

    def peek_top(self) -> ElementT:
        """Returns the top element without removing it.

        Raises:
            IndexError: If the stack is empty.
        """
        return self._elements[-1]

    def pop(self) -> ElementT:
        """Removes the top element and returns it.

        Raises:
            IndexError: If the stack is empty.
        """
        return self._elements.pop()
