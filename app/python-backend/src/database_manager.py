import datetime
import hashlib
import hmac
import logging
from typing import Any, Dict, List, Optional, Tuple, Union

import numpy as np
import pymongo
from bson.objectid import ObjectId
from utils import VertexMetadataT
from werkzeug.security import check_password_hash, generate_password_hash

"""
Database stores graph data in following format:
    {
        "name": <name, type=str>,
        "num_of_vertices": <|V|, type=int>,
        "last_entry_update": <datetime, type=datetime>,
        "vertices": [
            {
                "index": <index, type=int>,
                "N": <neighbourhood of vertex, type=List[int]>,
                "pos": <position in layout>
            }, ...
        ]
    }
"""


class MongoDatabaseManager:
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

    def __init__(
        self,
        db_uri: str,
        db_name: str,
        logger: Optional[logging.Logger] = None,
        temporary_graph_ttl_days: int = 0,
    ):
        self.client_handle = pymongo.MongoClient(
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
        """
        Creates the indexes the app queries rely on. Index creation is idempotent,
        so this runs on every startup. A failure here must not take the app down,
        it only means queries stay slow.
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
        """
        Graphs saved without a group are only reachable by their link, so they
        expire. The index only covers documents marked as temporary, which keeps
        grouped graphs and anything saved before this existed out of its reach.
        """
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

            # Mongo refuses to recreate a ttl index with a different lifetime.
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

    def fetch_data(self, graph_id: Union[ObjectId, str]) -> Optional[Dict[str, Any]]:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return None

        return self.db[self.GRAPH_DATA_COLLECTION].find_one({"_id": object_id})

    def push_new_entry(
        self,
        name: str,
        E_adj_list: List[List[int]],
        layout: List[Tuple[int, int]],
        vertices_metadata: VertexMetadataT,
        additional_config: Optional[Dict[str, Any]] = None,
        permanent: bool = False,
    ) -> str:
        n = len(E_adj_list)
        self.logger.info(f"Inserting new graph with name: {name}, num_of_vertices: {n}")
        result = self.db[self.GRAPH_DATA_COLLECTION].insert_one(
            {
                "name": name,
                "num_of_vertices": n,
                "last_entry_update": datetime.datetime.utcnow(),
                "retention": (
                    self.RETENTION_PERMANENT if permanent else self.RETENTION_TEMPORARY
                ),
                "vertices": [
                    (
                        {
                            "index": i,
                            "N": np.array(E_adj_list[i]).astype(int).tolist(),
                            "pos": list(layout[i]),
                        }
                        | vertices_metadata[i]
                    )
                    for i in range(0, n)
                ],
            }
            | (additional_config if additional_config is not None else {})
        )

        status = "success" if result.inserted_id else "failure"
        self.logger.info(f"Database insertion resulted in {status}")
        return str(result.inserted_id)

    def override_existing_entry(
        self,
        graph_id: Union[ObjectId, str],
        name: str,
        E_adj_list: List[List[int]],
        layout: List[Tuple[int, int]],
        vertices_metadata: VertexMetadataT,
        additional_config: Optional[Dict[str, Any]] = None,
    ) -> bool:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        self.logger.info(f"Updating graph entry for graph_id={object_id}")
        n = len(E_adj_list)
        result = self.db[self.GRAPH_DATA_COLLECTION].update_one(
            {"_id": object_id},
            {
                "$set": {
                    "name": name,
                    "num_of_vertices": n,
                    "last_entry_update": datetime.datetime.utcnow(),
                    "vertices": [
                        (
                            {
                                "index": i,
                                "N": np.array(E_adj_list[i]).astype(int).tolist(),
                                "pos": list(layout[i]),
                            }
                            | vertices_metadata[i]
                        )
                        for i in range(0, n)
                    ],
                }
                | (additional_config if additional_config is not None else {})
            },
        )

        return result.matched_count == 1

    def delete_graph(
        self, graph_id: Union[ObjectId, str], group_name: Optional[str] = None
    ) -> bool:
        """
        Returns False when nothing was deleted. Passing a group name keeps the
        permission check and the delete in one atomic operation, so a graph
        cannot be moved to another group in between.
        """
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        query: Dict[str, Any] = {"_id": object_id}
        if group_name is not None:
            query["group"] = group_name

        result = self.db[self.GRAPH_DATA_COLLECTION].delete_one(query)
        return result.deleted_count == 1

    def update_existing_entry(
        self, graph_id: Union[ObjectId, str], new_vals: Dict[str, Any]
    ) -> bool:
        object_id = self._to_object_id(graph_id)
        if object_id is None:
            return False

        result = self.db[self.GRAPH_DATA_COLLECTION].update_one(
            {"_id": object_id}, self._build_update_dict(new_vals)
        )
        return result.matched_count == 1

    # A full array and a delta on the same array would land in two different
    # mongo operators, which mongo rejects as a conflicting path.
    CONFLICTING_UPDATE_FIELDS = (
        ("favorites", "favorite_add"),
        ("favorites", "favorite_remove"),
        ("comments", "comment_add"),
        ("comments", "comment_remove"),
    )

    def _build_update_dict(self, new_vals: Dict[str, Any]) -> Dict[str, Any]:
        """
        Builds update dict for MongoDB update operation based on new_vals.
        Raises ValueError when the caller asked for something we cannot apply.
        """

        for array_field, delta_field in self.CONFLICTING_UPDATE_FIELDS:
            if array_field in new_vals and delta_field in new_vals:
                raise ValueError(
                    f"Cannot update {array_field} and {delta_field} in one request"
                )

        # Sets per operator
        ops: Dict[str, Dict[str, Any]] = {
            "$set": {},
            "$addToSet": {},
            "$pull": {},
            "$push": {},
        }

        set_part = ops["$set"]
        add_to_set = ops["$addToSet"]
        pull = ops["$pull"]
        push = ops["$push"]

        # full overwrite fields
        # simple fields
        for field in ("name",):
            if field in new_vals:
                set_part[field] = new_vals[field]

        # full arrays (full sync)
        for field in ("favorites", "comments"):
            if field in new_vals:
                set_part[field] = new_vals[field]

        # deltas
        if "favorite_add" in new_vals:
            add_to_set["favorites"] = new_vals["favorite_add"]
        if "favorite_remove" in new_vals:
            pull["favorites"] = new_vals["favorite_remove"]

        if "comment_add" in new_vals:
            push["comments"] = new_vals["comment_add"]
        if "comment_remove" in new_vals:
            pull["comments"] = {"id": new_vals["comment_remove"]}

        # Update in vertices
        # new_vals["vertices"] = List[Tuple[int, List[Tuple[str, Any]]]]
        if "vertices" in new_vals:
            vertices_updates_list: List[Tuple[int, List[Tuple[str, Any]]]] = new_vals[
                "vertices"
            ]
            for vertex_index, vertex_update_list in vertices_updates_list:
                for field, new_val in vertex_update_list:
                    if field in ("N", "index"):
                        raise ValueError(
                            f"Field {field} cannot be changed after creation"
                        )
                    set_part[f"vertices.{vertex_index}.{field}"] = new_val

        # always bump last_entry_update
        set_part["last_entry_update"] = datetime.datetime.utcnow()

        # Clean up empty operators
        return {op: payload for op, payload in ops.items() if payload}

    # Groups
    def get_group(self, group_name: str) -> Optional[Dict]:
        return self.db[self.GRAPH_GROUPS_COLLECTION].find_one(
            {"group_name": group_name}
        )

    def create_graph_group(self, group_name: str, password: str) -> bool:
        """
        Returns False if a group of that name already exists.
        """
        try:
            self.db[self.GRAPH_GROUPS_COLLECTION].insert_one(
                {
                    "group_name": group_name,
                    "password_hash": generate_password_hash(password),
                    "created_at": datetime.datetime.utcnow(),
                }
            )
            return True
        except pymongo.errors.DuplicateKeyError:
            return False

    def authorize_group(self, group_name: str, password: str) -> bool:
        """
        Creates the group when it does not exist yet, otherwise checks the password.
        The insert is what decides who creates the group, so two concurrent saves
        cannot end up with two groups of the same name.
        """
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
        # Groups created before this change hold a bare sha256 digest, while
        # werkzeug hashes carry the method name and the salt in the string.
        return len(stored_hash) == 64 and ":" not in stored_hash

    def _rehash_group_password(self, group_name: str, password_plain: str) -> None:
        self.logger.info(f"Upgrading password hash for group {group_name}")
        self.db[self.GRAPH_GROUPS_COLLECTION].update_one(
            {"group_name": group_name},
            {"$set": {"password_hash": generate_password_hash(password_plain)}},
        )

    def add_graph_to_group(
        self, graph_id: Union[ObjectId, str], group_name: str
    ) -> bool:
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

    def list_graphs_for_group(self, group_name: str) -> List[Dict[str, Any]]:
        """
        Returns list of graphs in given group with following fields:
        - id (string)
        - name
        - num_of_vertices
        - last_entry_update (ISO string or None)
        """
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

        result: List[Dict[str, Any]] = []
        for doc in cursor:
            result.append(
                {
                    "id": str(doc["_id"]),
                    "name": doc.get("name"),
                    "num_of_vertices": doc.get("num_of_vertices"),
                    "last_entry_update": (
                        doc.get("last_entry_update").isoformat()
                        if doc.get("last_entry_update") is not None
                        else None
                    ),
                }
            )

        return result

    def list_groups(self) -> List[Dict[str, Any]]:
        cursor = (
            self.db[self.GRAPH_GROUPS_COLLECTION]
            .find({})
            .sort("created_at", pymongo.DESCENDING)
        )
        result: List[Dict[str, Any]] = []
        for doc in cursor:
            result.append(
                {
                    "group_name": doc.get("group_name"),
                    "created_at": doc.get("created_at").isoformat()
                    if doc.get("created_at") is not None
                    else None,
                }
            )
        return result

    @staticmethod
    def is_valid_graph_id(graph_id: Union[ObjectId, str]) -> bool:
        return ObjectId.is_valid(graph_id)

    @staticmethod
    def _to_object_id(graph_id: Union[ObjectId, str]) -> Optional[ObjectId]:
        if isinstance(graph_id, ObjectId):
            return graph_id

        return ObjectId(graph_id) if ObjectId.is_valid(graph_id) else None
