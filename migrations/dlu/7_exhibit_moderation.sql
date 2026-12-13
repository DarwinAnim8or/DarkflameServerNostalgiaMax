-- Showcase moderation. blueprint_id/character_id are now the APPROVED model everyone sees (0 = none); a player's
-- new placement waits in pending_* until a moderator runs /exhibit approve (or /exhibit reject).
-- placed_at no longer auto-updates: pending changes must not move it; approval sets it explicitly.
-- Not idempotent: run once, like the other files in this folder.
ALTER TABLE `exhibit_models`
    MODIFY `placed_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    ADD COLUMN `pending_blueprint_id` BIGINT UNSIGNED NOT NULL DEFAULT 0,
    ADD COLUMN `pending_character_id` INT NOT NULL DEFAULT 0,
    ADD COLUMN `pending_at` TIMESTAMP NULL DEFAULT NULL;
