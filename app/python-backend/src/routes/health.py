from flask import Blueprint, jsonify
from routes.helpers import get_db_manager

health_bp = Blueprint("health", __name__)


@health_bp.route("/health", methods=["GET"])
def health():
    if not get_db_manager().ping():
        return jsonify({"status": "degraded", "database": "unreachable"}), 503

    return jsonify({"status": "ok", "database": "ok"}), 200
