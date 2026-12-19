"""Flask WSGI entry point for the DAGO Python backend service."""

from __future__ import annotations

import logging
import os

from database_manager import MongoDatabaseManager
from dotenv import load_dotenv
from flask import Flask
from flask_cors import CORS
from graph_data_storage import GraphDataStorage, SessionProtectionMiddleware
from routes import analysis_bp, export_bp, graph_bp, groups_bp, health_bp, search_bp

load_dotenv()

SERVICE_IP_ADDRESS = os.getenv("SERVICE_IP_ADDRESS", "0.0.0.0")
SERVICE_PORT = int(os.getenv("SERVICE_PORT", "30301"))
MONGODB_URI = os.getenv("MONGODB_URI", "")
MONGO_DB_NAME = os.getenv("MONGO_DB_NAME", "inz")
LAYOUT_SERVICE_IP_ADDRESS = os.getenv("LAYOUT_SERVICE_IP_ADDRESS", "cpp-backend")
LAYOUT_SERVICE_PORT = int(os.getenv("LAYOUT_SERVICE_PORT", "30311"))
MAX_CONTENT_LENGTH_MB = int(os.getenv("MAX_CONTENT_LENGTH_MB", "100"))
# Graphs saved without a group are dropped after this many days; 0 keeps them.
UNGROUPED_GRAPH_TTL_DAYS = int(os.getenv("UNGROUPED_GRAPH_TTL_DAYS", "30"))


def create_app(
    *,
    graph_storage: GraphDataStorage | None = None,
    db_manager: MongoDatabaseManager | None = None,
    ensure_db_indexes: bool = True,
) -> Flask:
    """Creates and configures the Flask application instance."""
    flask_app = Flask(__name__)
    CORS(flask_app)

    logging.basicConfig(level=logging.INFO)
    logger = logging.getLogger(__name__)

    storage = graph_storage or GraphDataStorage(logger=logger)
    manager = db_manager or MongoDatabaseManager(
        MONGODB_URI,
        MONGO_DB_NAME,
        logger=logger,
        temporary_graph_ttl_days=UNGROUPED_GRAPH_TTL_DAYS,
    )
    if ensure_db_indexes:
        manager.ensure_indexes()

    flask_app.config["LOGGER"] = logger
    flask_app.config["GRAPH_STORAGE"] = storage
    flask_app.config["DB_MANAGER"] = manager
    flask_app.config["LAYOUT_SERVICE_IP_ADDRESS"] = LAYOUT_SERVICE_IP_ADDRESS
    flask_app.config["LAYOUT_SERVICE_PORT"] = LAYOUT_SERVICE_PORT
    flask_app.config["MAX_CONTENT_LENGTH"] = MAX_CONTENT_LENGTH_MB * 1024 * 1024

    for blueprint in (
        graph_bp,
        health_bp,
        search_bp,
        groups_bp,
        analysis_bp,
        export_bp,
    ):
        flask_app.register_blueprint(blueprint)

    flask_app.wsgi_app = SessionProtectionMiddleware(flask_app.wsgi_app, storage)
    return flask_app


app = create_app()


if __name__ == "__main__":
    app.run(host=SERVICE_IP_ADDRESS, port=SERVICE_PORT)
