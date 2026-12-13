-- Blueprints that passed showcase review once (moderator, NexusDashboard-Alpha's AI, or placed by a moderator).
-- Placing one again on any showcase skips review; editing it in brick-by-brick removes it from here.
-- The world server also creates this table if it is missing (ExhibitModeration::EnsureTable).
CREATE TABLE IF NOT EXISTS `exhibit_approved_blueprints` (
    `blueprint_id` BIGINT UNSIGNED NOT NULL PRIMARY KEY,
    `approved_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);
-- Everything on a showcase today already passed review.
INSERT IGNORE INTO `exhibit_approved_blueprints`(`blueprint_id`) SELECT `blueprint_id` FROM `exhibit_models` WHERE `blueprint_id` <> 0;
