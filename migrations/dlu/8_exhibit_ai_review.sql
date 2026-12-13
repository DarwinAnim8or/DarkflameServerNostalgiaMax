-- AI pre-screen of pending showcase models, written by NexusDashboard-Alpha's showcase job.
-- ai_checked_blueprint says which pending blueprint the verdict belongs to; a new placement makes it stale.
-- ai_verdict: 'clean', 'flagged' or 'review' (the check could not decide: refusal, error, unreadable model).
-- Advisory only: a moderator still approves or rejects. Not idempotent: run once, like the other files here.
ALTER TABLE `exhibit_models`
    ADD COLUMN `ai_checked_blueprint` BIGINT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN `ai_verdict` VARCHAR(16) NULL DEFAULT NULL,
    ADD COLUMN `ai_reason` TEXT NULL,
    ADD COLUMN `ai_checked_at` TIMESTAMP NULL DEFAULT NULL;
