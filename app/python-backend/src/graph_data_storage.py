"""In-memory graph session storage with keepalive-based expiration."""

from __future__ import annotations

import logging
from collections.abc import Callable, Iterable, Iterator
from contextlib import contextmanager
from enum import Enum
from queue import Empty, Queue
from threading import Event, Lock, Thread
from time import monotonic
from typing import Any
from uuid import uuid4


class KeepaliveMessageType(Enum):
    """Lifecycle signal sent by the frontend session keepalive hook."""

    INTERVAL = 1
    VISIBLE = 2
    HIDDEN = 3
    CLOSED = 4

    @staticmethod
    def from_string(graph_display_state_str: str) -> KeepaliveMessageType:
        mapping = {
            "interval": KeepaliveMessageType.INTERVAL,
            "visible": KeepaliveMessageType.VISIBLE,
            "hidden": KeepaliveMessageType.HIDDEN,
            "closed": KeepaliveMessageType.CLOSED,
        }
        try:
            return mapping[graph_display_state_str]
        except KeyError as exc:
            raise ValueError("Unknown graph display state") from exc


# Setting `max_capacity` to a negative value disables the RAM capacity limit.
class GraphDataStorage:
    """Thread-safe in-memory store for active graph sessions.

    A background daemon thread drains keepalive events and evicts sessions that
    miss too many heartbeat cycles (or whose tab was closed).
    """

    DEFAULT_KEEPALIVE_MESSAGE_PROCESSOR_SLEEP_TIME_S = 5
    DEFAULT_MAX_NUM_OF_CYCLES_WITHOUT_KEEPALIVE = 5

    def __init__(
        self,
        max_capacity: int = -1,
        keepalive_message_processor_sleep_time_s: float = (
            DEFAULT_KEEPALIVE_MESSAGE_PROCESSOR_SLEEP_TIME_S
        ),
        max_num_of_cycles_without_keepalive: int = (
            DEFAULT_MAX_NUM_OF_CYCLES_WITHOUT_KEEPALIVE
        ),
        logger: logging.Logger | None = None,
        hidden_session_timeout_s: float = 86400,
    ) -> None:
        self.data_storage_running = True
        self.max_capacity = max_capacity
        self.graph_hashmap: dict[str, dict[str, Any]] = {}

        self.graph_cycles_without_keepalive_hashmap: dict[str, int] = {}
        self.graph_visible: dict[str, bool] = {}
        self.hidden_session_timeout_s = hidden_session_timeout_s

        self.keepalive_message_queue: Queue[tuple[str | None, Any, str]] = Queue()
        self.graph_hashmap_mutex = Lock()
        self.active_requests = 0
        self.keepalive_message_processor_sleep_time_s = (
            keepalive_message_processor_sleep_time_s
        )
        self.max_num_of_cycles_without_keepalive = max_num_of_cycles_without_keepalive
        self.logger: logging.Logger | None = logger
        self._stop_event = Event()

        self.keepalive_message_reader_thread = Thread(
            target=self._keepalive_message_processor_function,
            name="graph-keepalive-processor",
            daemon=True,
        )
        self.keepalive_message_reader_thread.start()

    def stop(self, timeout: float | None = 2.0) -> None:
        """Signals the background keepalive thread to stop and waits for it."""
        self.data_storage_running = False
        self._stop_event.set()
        if self.keepalive_message_reader_thread.is_alive():
            self.keepalive_message_reader_thread.join(timeout=timeout)

    def _drain_keepalive_queue(self) -> list[str]:
        """Processes all queued keepalive events and returns UUIDs closed by clients."""
        graphs_to_prune_uuids: list[str] = []

        while True:
            try:
                (
                    graph_uuid,
                    _timestamp,
                    event_type_str,
                ) = self.keepalive_message_queue.get_nowait()
            except Empty:
                break

            if self.logger:
                self.logger.debug("Keepalive event from queue: %s", graph_uuid)

            event_type: KeepaliveMessageType | None = None
            try:
                event_type = KeepaliveMessageType.from_string(event_type_str)
            except ValueError:
                if self.logger:
                    self.logger.debug(
                        "Ignoring unknown keepalive event type %r (%s)",
                        event_type_str,
                        type(event_type_str).__name__,
                    )

            if graph_uuid is None:
                continue

            with self.graph_hashmap_mutex:
                if graph_uuid not in self.graph_cycles_without_keepalive_hashmap:
                    continue

                self.graph_cycles_without_keepalive_hashmap[graph_uuid] = -1
                if event_type == KeepaliveMessageType.CLOSED:
                    graphs_to_prune_uuids.append(graph_uuid)
                elif event_type == KeepaliveMessageType.HIDDEN:
                    self.graph_visible[graph_uuid] = False
                elif event_type == KeepaliveMessageType.VISIBLE:
                    self.graph_visible[graph_uuid] = True

                if self.logger:
                    self.logger.debug(
                        "Graph visible for %s: %s",
                        graph_uuid,
                        self.graph_visible[graph_uuid],
                    )

        return graphs_to_prune_uuids

    def _advance_and_prune_sessions(self, closed_uuids: list[str]) -> list[str]:
        """Advances missed-heartbeat counters, removes closed/expired sessions."""
        with self.graph_hashmap_mutex:
            if not self.active_requests:
                for graph_uuid in self.graph_cycles_without_keepalive_hashmap:
                    self.graph_cycles_without_keepalive_hashmap[graph_uuid] += 1

        for graph_uuid in closed_uuids:
            self.delete_graph_data_for_id(graph_uuid)

        with self.graph_hashmap_mutex:
            if not self.active_requests:
                expired_uuids = [
                    graph_uuid
                    for graph_uuid, cycles in (
                        self.graph_cycles_without_keepalive_hashmap.items()
                    )
                    if cycles
                    > (
                        self.max_num_of_cycles_without_keepalive
                        if self.graph_visible[graph_uuid]
                        else self.hidden_session_timeout_s
                        / self.keepalive_message_processor_sleep_time_s
                    )
                ]
                for graph_uuid in expired_uuids:
                    self.graph_hashmap.pop(graph_uuid, None)
                    self.graph_cycles_without_keepalive_hashmap.pop(graph_uuid, None)
                    self.graph_visible.pop(graph_uuid, None)

            return list(self.graph_cycles_without_keepalive_hashmap)

    def _keepalive_message_processor_function(self) -> None:
        try:
            while self.data_storage_running and not self._stop_event.is_set():
                closed_uuids = self._drain_keepalive_queue()
                active_graph_uuids = self._advance_and_prune_sessions(closed_uuids)
                if self.logger:
                    self.logger.debug("Active graph UUIDs: %s", active_graph_uuids)
                self._stop_event.wait(self.keepalive_message_processor_sleep_time_s)
        except Exception:
            if self.logger:
                self.logger.exception("Exception in keepalive message processor")

    def register_new_graph_data(self, graph_data: dict[str, Any]) -> str:
        new_uuid = str(uuid4())
        with self.graph_hashmap_mutex:
            self.graph_hashmap[new_uuid] = graph_data
            self.graph_cycles_without_keepalive_hashmap[new_uuid] = 0
            self.graph_visible[new_uuid] = True
        return new_uuid

    def get_graph_data_for_id(self, uuid: str) -> dict[str, Any]:
        with self.graph_hashmap_mutex:
            if uuid not in self.graph_hashmap:
                raise RuntimeError(f"No graph data under uuid {uuid}")
            return self.graph_hashmap[uuid]

    def delete_graph_data_for_id(self, uuid: str) -> None:
        with self.graph_hashmap_mutex:
            if uuid not in self.graph_hashmap:
                return
            self.graph_hashmap.pop(uuid)
            self.graph_cycles_without_keepalive_hashmap.pop(uuid, None)
            self.graph_visible.pop(uuid, None)

    @contextmanager
    def protect_sessions(self) -> Iterator[None]:
        """Pauses session expiry while a synchronous worker handles a request."""
        started_at = monotonic()
        with self.graph_hashmap_mutex:
            self.active_requests += 1
        try:
            yield
        finally:
            with self.graph_hashmap_mutex:
                self.active_requests -= 1
                if (
                    not self.active_requests
                    and monotonic() - started_at
                    >= self.keepalive_message_processor_sleep_time_s
                ):
                    for uuid in self.graph_cycles_without_keepalive_hashmap:
                        self.graph_cycles_without_keepalive_hashmap[uuid] = 0


class SessionProtectionMiddleware:
    """Keeps session protection active until a response stream finishes or closes."""

    def __init__(
        self,
        app: Callable[[dict[str, Any], Callable[..., Any]], Iterable[bytes]],
        storage: GraphDataStorage,
    ) -> None:
        self.app = app
        self.storage = storage

    def __call__(
        self,
        environ: dict[str, Any],
        start_response: Callable[..., Any],
    ) -> Iterator[bytes]:
        with self.storage.protect_sessions():
            response = self.app(environ, start_response)
            try:
                yield from response
            finally:
                close = getattr(response, "close", None)
                if callable(close):
                    close()
