const appDbName = process.env.MONGO_DB_NAME || "dagmara";
const appUsername = process.env.MONGO_APP_USERNAME || "dagmara_app";
const appPassword = process.env.MONGO_APP_PASSWORD;

if (!appPassword) {
  throw new Error("MONGO_APP_PASSWORD is required");
}

db = db.getSiblingDB(appDbName);

db.createUser({
    user: appUsername,
    pwd: appPassword,
    roles: [
        { role: "readWrite", db: appDbName }
    ]
});

// Same indexes the backend creates on startup, so a fresh database is already
// set up before the first request arrives.
db.graph_data.createIndex({ group: 1, last_entry_update: -1 }, { name: "group_recent" });
db.graph_groups.createIndex({ group_name: 1 }, { name: "group_name_unique", unique: true });
