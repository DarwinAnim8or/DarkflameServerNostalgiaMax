-- AI review of pet and character names, written by NexusDashboard-Alpha's name job (app/name_review.py).
-- pet_names.approved: 2 approved, 1 waiting, 0 rejected; the AI decides waiting names (clean -> 2, else -> 0).
-- charinfo: the AI decides pending_name (clean -> name, else needs_rename = 1); name_ai_checked says which
-- pending_name the verdict belongs to, so a rename is checked again.
-- Not idempotent: run once, like the other files here.
ALTER TABLE `pet_names`
    ADD COLUMN `ai_verdict` VARCHAR(16) NULL DEFAULT NULL,
    ADD COLUMN `ai_reason` TEXT NULL,
    ADD COLUMN `ai_checked_at` TIMESTAMP NULL DEFAULT NULL;

ALTER TABLE `charinfo`
    ADD COLUMN `name_ai_checked` VARCHAR(35) NULL DEFAULT NULL,
    ADD COLUMN `name_ai_verdict` VARCHAR(16) NULL DEFAULT NULL,
    ADD COLUMN `name_ai_reason` TEXT NULL,
    ADD COLUMN `name_ai_checked_at` TIMESTAMP NULL DEFAULT NULL;
