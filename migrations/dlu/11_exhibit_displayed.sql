-- Every approved model a showcase pedestal has shown. The client cycles through all of them (random pick on each
-- refresh), so a showcase keeps growing instead of holding only the last placement.
-- The world server also creates this table if it is missing (ExhibitModeration::EnsureTable).
CREATE TABLE IF NOT EXISTS `exhibit_displayed` (
    `exhibit_instance` VARCHAR(64) NOT NULL,
    `blueprint_id` BIGINT UNSIGNED NOT NULL,
    `character_id` INT NOT NULL DEFAULT 0,
    `placed_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (`exhibit_instance`, `blueprint_id`)
);
INSERT IGNORE INTO `exhibit_displayed`(`exhibit_instance`, `blueprint_id`, `character_id`)
    SELECT `exhibit_instance`, `blueprint_id`, `character_id` FROM `exhibit_models` WHERE `blueprint_id` <> 0;
