-- Guilds (alpha 0.179.12 social feature). Members are keyed by charinfo id (no object bits).
CREATE TABLE IF NOT EXISTS `guilds` (
  `id` BIGINT NOT NULL AUTO_INCREMENT PRIMARY KEY,
  `name` VARCHAR(35) NOT NULL UNIQUE,
  `leader_id` BIGINT NOT NULL,
  `created_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS `guild_members` (
  `character_id` BIGINT NOT NULL PRIMARY KEY,
  `guild_id` BIGINT NOT NULL,
  `rank` TINYINT NOT NULL DEFAULT 0,
  `joined_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP,
  FOREIGN KEY (`guild_id`) REFERENCES `guilds`(`id`) ON DELETE CASCADE,
  FOREIGN KEY (`character_id`) REFERENCES `charinfo`(`id`) ON DELETE CASCADE
);
