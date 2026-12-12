-- NexusDashboard support, written by us so none of its Alembic migrations ever run on this database.
-- Matches the columns its app/models.py maps (main branch, Alembic head 1164e037907f). Every change only
-- adds a column or table; nothing existing is renamed, retyped or dropped (charinfo.prop_clone_id untouched).
-- After running this, run `flask db stamp head` in the dashboard so it believes its migrations are done.
-- Not idempotent: run once, like the other files in this folder.

-- accounts: Flask-User login/email fields ("ND Exclusive"). active must be 1 or the dashboard refuses the login.
ALTER TABLE accounts
    ADD COLUMN active BOOLEAN NOT NULL DEFAULT TRUE,
    ADD COLUMN email_confirmed_at DATETIME NULL,
    ADD COLUMN email VARCHAR(255) NULL DEFAULT '';

-- play_keys: notes and use counter shown on the play key pages.
ALTER TABLE play_keys
    ADD COLUMN notes TEXT NULL,
    ADD COLUMN times_used INT NOT NULL DEFAULT 0;

-- pet_names: owner for the pet name moderation page (no foreign key, same as the dashboard's final state).
ALTER TABLE pet_names
    ADD COLUMN owner_id BIGINT NULL;

-- bug_reports: resolution tracking. "resoleved_by_id" is the dashboard's spelling and must stay that way.
ALTER TABLE bug_reports
    ADD COLUMN resolved_time TIMESTAMP NULL DEFAULT NULL,
    ADD COLUMN resoleved_by_id INT NULL,
    ADD COLUMN resolution TEXT NULL,
    ADD COLUMN reporter_id BIGINT NOT NULL DEFAULT 0;

-- properties: appended last, so the server's positional reads of SELECT * FROM properties are unaffected.
ALTER TABLE properties
    ADD COLUMN performance_cost DOUBLE(20, 15) NULL DEFAULT 0.0;

-- properties_contents: newer-DLU model columns the dashboard selects. The server's insert in
-- PropertyManagementComponent::Save names its columns, so these defaults fill in.
ALTER TABLE properties_contents
    ADD COLUMN model_name TEXT NOT NULL DEFAULT (''),
    ADD COLUMN model_description TEXT NOT NULL DEFAULT (''),
    ADD COLUMN behavior_1 BIGINT NULL DEFAULT 0,
    ADD COLUMN behavior_2 BIGINT NULL DEFAULT 0,
    ADD COLUMN behavior_3 BIGINT NULL DEFAULT 0,
    ADD COLUMN behavior_4 BIGINT NULL DEFAULT 0,
    ADD COLUMN behavior_5 BIGINT NULL DEFAULT 0;

-- leaderboard: the dashboard maps the newer DLU layout. Read-only generated aliases over our time/score
-- columns, so LeaderboardManager keeps working unchanged. The dashboard only displays these.
ALTER TABLE leaderboard
    ADD COLUMN primaryScore BIGINT UNSIGNED AS (score) VIRTUAL,
    ADD COLUMN secondaryScore BIGINT UNSIGNED AS (time) VIRTUAL,
    ADD COLUMN tertiaryScore BIGINT UNSIGNED AS (0) VIRTUAL,
    ADD COLUMN numWins INT UNSIGNED AS (0) VIRTUAL,
    ADD COLUMN timesPlayed INT UNSIGNED AS (0) VIRTUAL;

-- Dashboard-only tables.
CREATE TABLE IF NOT EXISTS account_invites (
    id INT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    email VARCHAR(255) NOT NULL,
    invited_by_user_id INT NULL,
    token VARCHAR(100) NOT NULL DEFAULT '',
    FOREIGN KEY (invited_by_user_id) REFERENCES accounts(id) ON DELETE CASCADE
);

CREATE TABLE IF NOT EXISTS audit_logs (
    id INT NOT NULL AUTO_INCREMENT PRIMARY KEY,
    account_id INT NOT NULL,
    action TEXT NOT NULL,
    date TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP(),
    FOREIGN KEY (account_id) REFERENCES accounts(id) ON DELETE CASCADE
);

-- Economy reports; data is gzip-compressed JSON.
CREATE TABLE IF NOT EXISTS reports (
    data MEDIUMBLOB NOT NULL,
    report_type VARCHAR(35) NOT NULL,
    date DATE NOT NULL,
    PRIMARY KEY (report_type, date)
);
