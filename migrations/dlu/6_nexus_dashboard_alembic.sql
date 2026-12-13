-- Mark NexusDashboard's own Alembic migrations as applied (head 1164e037907f), so `flask db upgrade` finds nothing
-- to do: 5_nexus_dashboard.sql already made the schema changes it needs, without its charinfo/prop_clone_id rewrite.
-- Its docker entrypoint runs `flask db upgrade` on every start; we override that, and this table is the safety net.
-- When the dashboard adds a new Alembic revision, port its changes into a new file here and update the version below.
CREATE TABLE IF NOT EXISTS alembic_version (
    version_num VARCHAR(32) NOT NULL PRIMARY KEY
);
DELETE FROM alembic_version;
INSERT INTO alembic_version (version_num) VALUES ('1164e037907f');
