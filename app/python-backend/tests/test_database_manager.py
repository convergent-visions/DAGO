"""Regression tests for MongoDatabaseManager using an in-memory fake MongoDB."""

from __future__ import annotations

import hashlib
from dataclasses import dataclass
from typing import Any

import pymongo
import pytest
from bson.objectid import ObjectId
from database_manager import MongoDatabaseManager


@dataclass
class _InsertOneResult:
    inserted_id: Any


@dataclass
class _UpdateResult:
    matched_count: int


@dataclass
class _DeleteResult:
    deleted_count: int


class _FakeCursor:
    def __init__(self, docs: list[dict[str, Any]]) -> None:
        self._docs = docs

    def sort(self, field: str, direction: int) -> _FakeCursor:
        self._docs.sort(key=lambda d: d.get(field), reverse=(direction < 0))
        return self

    def __iter__(self):
        return iter(self._docs)


class _FakeCollection:
    def __init__(self) -> None:
        self.docs: list[dict[str, Any]] = []
        self.indexes: dict[str, dict[str, Any]] = {}
        self._id_counter = 1

    def create_index(self, keys: Any, *, name: str, **kwargs: Any) -> str:
        existing = self.indexes.get(name)
        if existing is not None and existing != {"keys": keys, **kwargs}:
            raise pymongo.errors.OperationFailure(
                "Index options conflict",
                code=MongoDatabaseManager.INDEX_OPTIONS_CONFLICT,
            )
        self.indexes[name] = {"keys": keys, **kwargs}
        return name

    def index_information(self) -> dict[str, Any]:
        return dict(self.indexes)

    def drop_index(self, name: str) -> None:
        self.indexes.pop(name, None)

    def insert_one(self, doc: dict[str, Any]) -> _InsertOneResult:
        if "group_name" in doc and any(
            d.get("group_name") == doc["group_name"] for d in self.docs
        ):
            raise pymongo.errors.DuplicateKeyError("duplicate group_name")
        stored = dict(doc)
        if "_id" not in stored:
            stored["_id"] = ObjectId(f"{self._id_counter:024x}")
            self._id_counter += 1
        self.docs.append(stored)
        return _InsertOneResult(inserted_id=stored["_id"])

    def find_one(self, query: dict[str, Any]) -> dict[str, Any] | None:
        for doc in self.docs:
            if all(doc.get(k) == v for k, v in query.items()):
                return doc
        return None

    def find(
        self, query: dict[str, Any], projection: dict[str, int] | None = None
    ) -> _FakeCursor:
        matched = [
            doc for doc in self.docs if all(doc.get(k) == v for k, v in query.items())
        ]
        if projection is not None:
            matched = [{k: doc[k] for k in projection if k in doc} for doc in matched]
        return _FakeCursor(matched)

    def update_one(
        self, query: dict[str, Any], update: dict[str, Any]
    ) -> _UpdateResult:
        doc = self.find_one(query)
        if doc is None:
            return _UpdateResult(matched_count=0)
        if "$set" in update:
            for key, val in update["$set"].items():
                if key.startswith("vertices."):
                    _, idx_str, field = key.split(".", 2)
                    doc["vertices"][int(idx_str)][field] = val
                else:
                    doc[key] = val
        if "$addToSet" in update:
            for key, val in update["$addToSet"].items():
                arr = doc.setdefault(key, [])
                if val not in arr:
                    arr.append(val)
        if "$push" in update:
            for key, val in update["$push"].items():
                doc.setdefault(key, []).append(val)
        if "$pull" in update:
            for key, val in update["$pull"].items():
                arr = doc.get(key, [])
                if isinstance(val, dict):
                    doc[key] = [
                        item
                        for item in arr
                        if not all(item.get(k) == v for k, v in val.items())
                    ]
                else:
                    doc[key] = [item for item in arr if item != val]
        return _UpdateResult(matched_count=1)

    def delete_one(self, query: dict[str, Any]) -> _DeleteResult:
        for idx, doc in enumerate(self.docs):
            if all(doc.get(k) == v for k, v in query.items()):
                self.docs.pop(idx)
                return _DeleteResult(deleted_count=1)
        return _DeleteResult(deleted_count=0)


class _FakeDatabase:
    def __init__(self, *, ping_ok: bool = True) -> None:
        self._collections: dict[str, _FakeCollection] = {}
        self._ping_ok = ping_ok

    def __getitem__(self, name: str) -> _FakeCollection:
        return self._collections.setdefault(name, _FakeCollection())

    def command(self, name: str) -> dict[str, int]:
        if name == "ping" and not self._ping_ok:
            raise pymongo.errors.PyMongoError("connection refused")
        return {"ok": 1}


def _make_manager(
    *, ttl_days: int = 30, ping_ok: bool = True
) -> tuple[MongoDatabaseManager, _FakeDatabase]:
    db = _FakeDatabase(ping_ok=ping_ok)
    manager = object.__new__(MongoDatabaseManager)
    manager.client_handle = None  # type: ignore[assignment]
    manager.db = db  # type: ignore[assignment]
    manager.logger = pymongo.errors and __import__("logging").getLogger("test")
    manager.temporary_graph_ttl_days = max(ttl_days, 0)
    return manager, db


def test_push_fetch_override_and_delete_graph() -> None:
    manager, _ = _make_manager()

    graph_id = manager.push_new_entry(
        name="demo",
        E_adj_list=[[1], []],
        layout=[(0.0, 0.0), (10.0, 20.0)],
        vertices_metadata=[{"name": "root"}, {"name": "leaf"}],
        additional_config={"space_size": 128},
    )
    assert manager.is_valid_graph_id(graph_id)
    assert not manager.is_valid_graph_id("not-an-object-id")

    doc = manager.fetch_data(graph_id)
    assert doc is not None
    assert doc["retention"] == MongoDatabaseManager.RETENTION_TEMPORARY
    assert doc["vertices"][0]["N"] == [1]
    assert doc["vertices"][1]["pos"] == [10.0, 20.0]
    assert doc["space_size"] == 128

    assert manager.override_existing_entry(
        graph_id=graph_id,
        name="demo-v2",
        E_adj_list=[[], []],
        layout=[(1.0, 2.0), (3.0, 4.0)],
        vertices_metadata=[{"name": "a"}, {"name": "b"}],
    )
    updated = manager.fetch_data(graph_id)
    assert updated is not None and updated["name"] == "demo-v2"

    assert manager.add_graph_to_group(graph_id, "team-a")
    grouped = manager.fetch_data(graph_id)
    assert grouped is not None
    assert grouped["retention"] == MongoDatabaseManager.RETENTION_PERMANENT

    # Atomic group guard refuses deletion with wrong group.
    assert not manager.delete_graph(graph_id, group_name="team-b")
    assert manager.delete_graph(graph_id, group_name="team-a")
    assert manager.fetch_data(graph_id) is None


def test_update_dict_validation_and_deltas() -> None:
    manager, _ = _make_manager()
    graph_id = manager.push_new_entry(
        name="g",
        E_adj_list=[[1], []],
        layout=[(0.0, 0.0), (1.0, 1.0)],
        vertices_metadata=[{"name": "v0"}, {"name": "v1"}],
    )

    assert manager.update_existing_entry(
        graph_id,
        {
            "favorite_add": 1,
            "comment_add": {"id": "c1", "nodeIndex": 0, "text": "hi"},
            "vertices": [(0, [("name", "renamed")])],
        },
    )
    doc = manager.fetch_data(graph_id)
    assert doc is not None
    assert doc["favorites"] == [1]
    assert doc["comments"] == [{"id": "c1", "nodeIndex": 0, "text": "hi"}]
    assert doc["vertices"][0]["name"] == "renamed"

    with pytest.raises(ValueError, match="Cannot update favorites and favorite_add"):
        manager.update_existing_entry(graph_id, {"favorites": [], "favorite_add": 1})

    with pytest.raises(ValueError, match="Field N cannot be changed"):
        manager.update_existing_entry(graph_id, {"vertices": [(0, [("N", [])])]})


def test_group_auth_and_legacy_sha256_upgrade() -> None:
    manager, db = _make_manager()
    assert manager.authorize_group("bio", "secret")
    assert manager.verify_group_password("bio", "secret")
    assert not manager.verify_group_password("bio", "wrong")

    # Seed a legacy SHA-256 group and verify automatic upgrade on login.
    legacy_digest = hashlib.sha256(b"oldpass").hexdigest()
    db[MongoDatabaseManager.GRAPH_GROUPS_COLLECTION].insert_one(
        {"group_name": "legacy", "password_hash": legacy_digest, "created_at": None}
    )
    assert not manager.verify_group_password("legacy", "wrong")
    assert manager.verify_group_password("legacy", "oldpass")
    upgraded = manager.get_group("legacy")
    assert upgraded is not None and upgraded["password_hash"] != legacy_digest
    assert manager.verify_group_password("legacy", "oldpass")


def test_ttl_index_creation_update_and_removal() -> None:
    manager, db = _make_manager(ttl_days=10)
    manager.ensure_indexes()
    col = db[MongoDatabaseManager.GRAPH_DATA_COLLECTION]
    assert col.indexes[MongoDatabaseManager.TTL_INDEX_NAME]["expireAfterSeconds"] == (
        10 * 86400
    )

    # Updating TTL triggers conflict recovery (drop + recreate).
    manager.temporary_graph_ttl_days = 7
    manager.ensure_indexes()
    assert col.indexes[MongoDatabaseManager.TTL_INDEX_NAME]["expireAfterSeconds"] == (
        7 * 86400
    )

    # Disabling retention drops the TTL index.
    manager.temporary_graph_ttl_days = 0
    manager.ensure_indexes()
    assert MongoDatabaseManager.TTL_INDEX_NAME not in col.indexes

    bad_manager, _ = _make_manager(ping_ok=False)
    assert not bad_manager.ping()
