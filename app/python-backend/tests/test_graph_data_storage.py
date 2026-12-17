"""Regression tests for in-memory session storage and keepalive expiration."""

from __future__ import annotations

import logging
import time

import pytest
from graph_data_storage import (
    GraphDataStorage,
    KeepaliveMessageType,
    SessionProtectionMiddleware,
)


def test_keepalive_message_type_parsing() -> None:
    assert KeepaliveMessageType.from_string("interval") is KeepaliveMessageType.INTERVAL
    assert KeepaliveMessageType.from_string("visible") is KeepaliveMessageType.VISIBLE
    assert KeepaliveMessageType.from_string("hidden") is KeepaliveMessageType.HIDDEN
    assert KeepaliveMessageType.from_string("closed") is KeepaliveMessageType.CLOSED
    assert KeepaliveMessageType.INTERVAL.value == 1
    with pytest.raises(ValueError, match="Unknown graph display state"):
        KeepaliveMessageType.from_string("invalid")


def test_register_fetch_delete_and_closed_keepalive() -> None:
    storage = GraphDataStorage(
        keepalive_message_processor_sleep_time_s=0.02,
        max_num_of_cycles_without_keepalive=50,
        logger=logging.getLogger("test"),
    )
    try:
        uid = storage.register_new_graph_data({"name": "g1"})
        assert storage.get_graph_data_for_id(uid) == {"name": "g1"}

        storage.keepalive_message_queue.put((uid, "2026-01-01", "closed"))
        deadline = time.monotonic() + 1.0
        while uid in storage.graph_hashmap and time.monotonic() < deadline:
            time.sleep(0.01)

        with pytest.raises(RuntimeError, match="No graph data under uuid"):
            storage.get_graph_data_for_id(uid)
    finally:
        storage.stop()


def test_visible_session_expires_while_hidden_session_survives() -> None:
    storage = GraphDataStorage(
        keepalive_message_processor_sleep_time_s=0.02,
        max_num_of_cycles_without_keepalive=2,
        hidden_session_timeout_s=10.0,
    )
    try:
        visible_uid = storage.register_new_graph_data({"name": "visible"})
        hidden_uid = storage.register_new_graph_data({"name": "hidden"})
        storage.keepalive_message_queue.put((hidden_uid, "", "hidden"))

        deadline = time.monotonic() + 1.0
        while visible_uid in storage.graph_hashmap and time.monotonic() < deadline:
            time.sleep(0.01)

        assert visible_uid not in storage.graph_hashmap
        assert hidden_uid in storage.graph_hashmap
    finally:
        storage.stop()


def test_session_protection_middleware_blocks_expiry_during_stream() -> None:
    storage = GraphDataStorage(
        keepalive_message_processor_sleep_time_s=0.02,
        max_num_of_cycles_without_keepalive=1,
    )
    try:
        uid = storage.register_new_graph_data({"name": "protected"})
        closed_called = False

        class _StreamingResponse:
            def __iter__(self):
                assert storage.active_requests == 1
                time.sleep(0.08)
                yield b"chunk1"

            def close(self) -> None:
                nonlocal closed_called
                closed_called = True

        middleware = SessionProtectionMiddleware(
            lambda _env, _start: _StreamingResponse(), storage
        )
        chunks = list(middleware({}, lambda *_a: None))
        assert chunks == [b"chunk1"]
        assert closed_called
        assert storage.active_requests == 0
        assert uid in storage.graph_hashmap
    finally:
        storage.stop()
