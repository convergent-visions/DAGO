"""MongoDB persistence layer for graphs and password-protected graph groups.

Database stores graph documents in the following format::

    {
        "name": <str>,
        "num_of_vertices": <int>,
        "last_entry_update": <naive UTC datetime>,
        "retention": "temporary" | "permanent",
        "vertices": [
            {
                "index": <int>,
                "N": <list[int]>,
                "pos": <[float, float]>,
                ...vertex metadata fields
            },
            ...
        ],
    }
"""

from __future__ import annotations

import datetime
import hashlib
import hmac
import logging
from collections.abc import Sequence
from typing import Any

import pymongo
from bson.objectid import ObjectId
from utils import VertexMetadataT
from werkzeug.security import check_password_hash, generate_password_hash


def _utcnow_naive() -> datetime.datetime:
    """Returns a naive UTC datetime matching PyMongo's default BSON representation."""
    return datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None)


class MongoDatabaseManager:
    """Manages graph documents, group credentials, and indexes in MongoDB."""

    GRAPH_DATA_COLLECTION = "graph_data"
    GRAPH_GROUPS_COLLECTION = "graph_groups"

    RETENTION_TEMPORARY = "temporary"
    RETENTION_PERMANENT = "permanent"
    TTL_INDEX_NAME = "temporary_graph_ttl"
    INDEX_OPTIONS_CONFLICT = 85

    CONNECT_TIMEOUT_MS = 3000
    SERVER_SELECTION_TIMEOUT_MS = 3000
    # Generous on purpose: a single graph document can be a few megabytes.
    SOCKET_TIMEOUT_MS = 60000

    # A full array and a delta on the same array would land in two different
    # MongoDB operators, which MongoDB rejects as a conflicting path.
    CONFLICTING_UPDATE_FIELDS = (
        ("favorites", "favorite_add"),
        ("favorites", "favorite_remove"),
        ("comments", "comment_add"),
        ("comments", "comment_remove"),
    )

    def __init__(
        self,
        db_uri: str,
        db_name: str,
        logger: logging.Logger | None = None,
        temporary_graph_ttl_days: int = 0,
    ) -> None:
        self.client_handle: pymongo.MongoClient[dict[str, Any]] = pymongo.MongoClient(
            db_uri,
            connectTimeoutMS=self.CONNECT_TIMEOUT_MS,
            serverSelectionTimeoutMS=self.SERVER_SELECTION_TIMEOUT_MS,
            socketTimeoutMS=self.SOCKET_TIMEOUT_MS,
            retryWrites=True,
        )
        self.db = self.client_handle[db_name]
        self.logger = logger or logging.getLogger(__name__)
        self.temporary_graph_ttl_days = max(temporary_graph_ttl_days, 0)

    def ping(self) -> bool:
        try:
            self.db.command("ping")
            return True
        except pymongo.errors.PyMongoError as e:
            self.logger.warning(f"Database ping failed: {e}")
            return False

    def ensure_indexes(self) -> None:
        """Creates the indexes the app queries rely on (idempotent on startup).

        A failure here must not take the app down; it only means queries stay
        slow.
        """
        try:
            self.db[self.GRAPH_DATA_COLLECTION].create_index(
                [
                    ("group", pymongo.ASCENDING),
                    ("last_entry_update", pymongo.DESCENDING),
                ],
                name="group_recent",
            )
            self.db[self.GRAPH_GROUPS_COLLECTION].create_index(
                [("group_name", pymongo.ASCENDING)],
                name="group_name_unique",
                unique=True,
            )
            self._ensure_temporary_graph_ttl()
        except pymongo.errors.PyMongoError as e:
            self.logger.error(f"Could not create indexes: {e}")

    def _ensure_temporary_graph_ttl(self) -> None:
        """Maintains the TTL index for ungrouped (temporary) graphs."""
        collection = self.db[self.GRAPH_DATA_COLLECTION]

        if not self.temporary_graph_ttl_days:
            if self.TTL_INDEX_NAME in collection.index_information():
                self.logger.info("Retention is off, dropping the expiry index")
                collection.drop_index(self.TTL_INDEX_NAME)
            return

        ttl_seconds = self.temporary_graph_ttl_days * 24 * 60 * 60
        try:
            self._create_ttl_index(ttl_seconds)
        except pymongo.errors.OperationFailure as e:
            if e.code != self.INDEX_OPTIONS_CONFLICT:
                raise

            # Mongo refuses to recreate a TTL index with a different lifetime.
            # Changing it with collMod would need dbAdmin, which the app user
            # does not have, so drop the index and build it again. Dropping an
            # index never touches the documents.
            self.logger.info(f"Changing graph expiry to {ttl_seconds}s")
            collection.drop_index(self.TTL_INDEX_NAME)
            self._create_ttl_index(ttl_seconds)

    def _create_ttl_index(self, ttl_seconds: int) -> None:
        self.db[self.GRAPH_DATA_COLLECTION].create_index(
            [("last_entry_update", pymongo.ASCENDING)],
            name=self.TTL_INDEX_NAME,
            expireAfterSeconds=ttl_seconds,
            partialFilterExpression={"retention": self.RETENTION_TEMPORARY},
        )

    @staticmethod
    def _build_graph_document(
        name: str,
        E_adj_list: Sequence[Sequence[int]],
        layout: Sequence[Sequence[float]],
        vertices_metadata: Sequence[VertexMetadataT],
        additional_config: dict[str, Any] | None = None,
        *,
        retention: str | None = None,
    ) -> dict[str, Any]:
        """Serializes graph topology, layout, and metadata into a MongoDB document."""
        n = len(E_adj_list)
        doc: dict[str, Any] = {
            "name": name,
            "num_of_vertices": n,
            "last_entry_update": _utcnow_naive(),
            "vertices": [
                {
                    "index": i,
                    "N": [int(neighbor) for neighbor in E_adj_list[i]],
                    "pos": list(layout[i]),
                    **vertices_metadata[i],
                }
                for i in range(n)
            ],
        }
        if retention is not None:
            doc["retention"] = retention
        if additional_config is not None:
            doc.update(additional_config)
        return doc

    def fetch_data(self, graph_id: ObjectId | str) -> dict[str, Any] | None:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return None
        return self.db[self.GRAPH_DATA_COLLECTION].find_one({"_id": object_id})

    def push_new_entry(
        self,
        name: str,
        E_adj_list: Sequence[Sequence[int]],
        layout: Sequence[Sequence[float]],
        vertices_metadata: Sequence[VertexMetadataT],
        additional_config: dict[str, Any] | None = None,
        permanent: bool = False,
    ) -> str:
        n = len(E_adj_list)
        self.logger.info(f"Inserting new graph with name: {name}, num_of_vertices: {n}")
        retention = self.RETENTION_PERMANENT if permanent else self.RETENTION_TEMPORARY
        document = self._build_graph_document(
            name=name,
            E_adj_list=E_adj_list,
            layout=layout,
            vertices_metadata=vertices_metadata,
            additional_config=additional_config,
            retention=retention,
        )
        result = self.db[self.GRAPH_DATA_COLLECTION].insert_one(document)
        status = "success" if result.inserted_id else "failure"
        self.logger.info(f"Database insertion resulted in {status}")
        return str(result.inserted_id)

    def override_existing_entry(
        self,
        graph_id: ObjectId | str,
        name: str,
        E_adj_list: Sequence[Sequence[int]],
        layout: Sequence[Sequence[float]],
        vertices_metadata: Sequence[VertexMetadataT],
        additional_config: dict[str, Any] | None = None,
    ) -> bool:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        self.logger.info(f"Updating graph entry for graph_id={object_id}")
        document = self._build_graph_document(
            name=name,
            E_adj_list=E_adj_list,
            layout=layout,
            vertices_metadata=vertices_metadata,
            additional_config=additional_config,
        )
        result = self.db[self.GRAPH_DATA_COLLECTION].update_one(
            {"_id": object_id},
            {"$set": document},
        )
        return result.matched_count == 1

    def delete_graph(
        self, graph_id: ObjectId | str, group_name: str | None = None
    ) -> bool:
        """Deletes a graph atomically, optionally constrained to ``group_name``."""
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        query: dict[str, Any] = {"_id": object_id}
        if group_name is not None:
            query["group"] = group_name

        result = self.db[self.GRAPH_DATA_COLLECTION].delete_one(query)
        return result.deleted_count == 1

    def update_existing_entry(
        self, graph_id: ObjectId | str, new_vals: dict[str, Any]
    ) -> bool:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        result = self.db[self.GRAPH_DATA_COLLECTION].update_one(
            {"_id": object_id}, self._build_update_dict(new_vals)
        )
        return result.matched_count == 1

    def _build_update_dict(self, new_vals: dict[str, Any]) -> dict[str, Any]:
        """Builds a MongoDB update document from ``new_vals``.

        Raises:
            ValueError: If conflicting array/delta fields or immutable vertex
                fields (``N``, ``index``) are requested.
        """
        for array_field, delta_field in self.CONFLICTING_UPDATE_FIELDS:
            if array_field in new_vals and delta_field in new_vals:
                raise ValueError(
                    f"Cannot update {array_field} and {delta_field} in one request"
                )

        ops: dict[str, dict[str, Any]] = {
            "$set": {},
            "$addToSet": {},
            "$pull": {},
            "$push": {},
        }
        set_part = ops["$set"]

        for field in ("name", "favorites", "comments"):
            if field in new_vals:
                set_part[field] = new_vals[field]

        if "favorite_add" in new_vals:
            ops["$addToSet"]["favorites"] = new_vals["favorite_add"]
        if "favorite_remove" in new_vals:
            ops["$pull"]["favorites"] = new_vals["favorite_remove"]

        if "comment_add" in new_vals:
            ops["$push"]["comments"] = new_vals["comment_add"]
        if "comment_remove" in new_vals:
            ops["$pull"]["comments"] = {"id": new_vals["comment_remove"]}

        if "vertices" in new_vals:
            vertices_updates: list[tuple[int, list[tuple[str, Any]]]] = new_vals[
                "vertices"
            ]
            for vertex_index, vertex_update_list in vertices_updates:
                for field, new_val in vertex_update_list:
                    if field in ("N", "index"):
                        raise ValueError(
                            f"Field {field} cannot be changed after creation"
                        )
                    set_part[f"vertices.{vertex_index}.{field}"] = new_val

        set_part["last_entry_update"] = _utcnow_naive()
        return {op: payload for op, payload in ops.items() if payload}

    def get_group(self, group_name: str) -> dict[str, Any] | None:
        return self.db[self.GRAPH_GROUPS_COLLECTION].find_one(
            {"group_name": group_name}
        )

    def create_graph_group(self, group_name: str, password: str) -> bool:
        """Creates a group; returns ``False`` if a group with that name exists."""
        try:
            self.db[self.GRAPH_GROUPS_COLLECTION].insert_one(
                {
                    "group_name": group_name,
                    "password_hash": generate_password_hash(password),
                    "created_at": _utcnow_naive(),
                }
            )
            return True
        except pymongo.errors.DuplicateKeyError:
            return False

    def authorize_group(self, group_name: str, password: str) -> bool:
        """Creates the group if missing, otherwise verifies its password."""
        if self.create_graph_group(group_name, password):
            return True
        return self.verify_group_password(group_name, password)

    def verify_group_password(self, name: str, password_plain: str) -> bool:
        group = self.get_group(name)
        if group is None:
            return False

        stored_hash = group.get("password_hash", "")
        if self._is_legacy_hash(stored_hash):
            legacy_hash = hashlib.sha256(password_plain.encode("utf-8")).hexdigest()
            if not hmac.compare_digest(stored_hash, legacy_hash):
                return False
            self._rehash_group_password(name, password_plain)
            return True

        return check_password_hash(stored_hash, password_plain)

    @staticmethod
    def _is_legacy_hash(stored_hash: str) -> bool:
        # Legacy groups hold a bare SHA-256 hex digest; werkzeug hashes include
        # method and salt separated by colons.
        return len(stored_hash) == 64 and ":" not in stored_hash

    def _rehash_group_password(self, group_name: str, password_plain: str) -> None:
        self.logger.info(f"Upgrading password hash for group {group_name}")
        self.db[self.GRAPH_GROUPS_COLLECTION].update_one(
            {"group_name": group_name},
            {"$set": {"password_hash": generate_password_hash(password_plain)}},
        )

    def add_graph_to_group(self, graph_id: ObjectId | str, group_name: str) -> bool:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        result = self.db[self.GRAPH_DATA_COLLECTION].update_one(
            {"_id": object_id},
            {
                "$set": {
                    "group": group_name,
                    "retention": self.RETENTION_PERMANENT,
                }
            },
        )
        return result.matched_count == 1

    def list_graphs_for_group(self, group_name: str) -> list[dict[str, Any]]:
        """Returns metadata summaries for graphs in ``group_name``, newest first."""
        cursor = (
            self.db[self.GRAPH_DATA_COLLECTION]
            .find(
                {"group": group_name},
                {
                    "_id": 1,
                    "name": 1,
                    "num_of_vertices": 1,
                    "last_entry_update": 1,
                },
            )
            .sort("last_entry_update", pymongo.DESCENDING)
        )

        return [
            {
                "id": str(doc["_id"]),
                "name": doc.get("name"),
                "num_of_vertices": doc.get("num_of_vertices"),
                "last_entry_update": (
                    doc["last_entry_update"].isoformat()
                    if doc.get("last_entry_update") is not None
                    else None
                ),
            }
            for doc in cursor
        ]

    def list_groups(self) -> list[dict[str, Any]]:
        cursor = (
            self.db[self.GRAPH_GROUPS_COLLECTION]
            .find({})
            .sort("created_at", pymongo.DESCENDING)
        )
        return [
            {
                "group_name": doc.get("group_name"),
                "created_at": (
                    doc["created_at"].isoformat()
                    if doc.get("created_at") is not None
                    else None
                ),
            }
            for doc in cursor
        ]

    @staticmethod
    def is_valid_graph_id(graph_id: ObjectId | str) -> bool:
        return ObjectId.is_valid(graph_id)

    @staticmethod
    def _to_object_id(graph_id: ObjectId | str) -> ObjectId | None:
        if isinstance(graph_id, ObjectId):
            return graph_id
        return ObjectId(graph_id) if ObjectId.is_valid(graph_id) else None
