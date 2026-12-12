-- Showcase exhibit pedestals: which UGC blueprint each exhibit instance currently displays.
CREATE TABLE IF NOT EXISTS `exhibit_models` (
  `exhibit_instance` VARCHAR(64) NOT NULL PRIMARY KEY,
  `blueprint_id` BIGINT UNSIGNED NOT NULL,
  `character_id` INT NOT NULL DEFAULT 0,
  `placed_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP ON UPDATE CURRENT_TIMESTAMP
);
