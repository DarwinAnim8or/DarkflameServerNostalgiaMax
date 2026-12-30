-- Votes on showcase models, and the reputation they give. The world server also creates these tables if they are
-- missing (ExhibitVotes::EnsureTables).

-- One vote per account per model. vote_day = days since 1970-01-01 UTC, for the daily limit.
CREATE TABLE IF NOT EXISTS `exhibit_votes` (
    `blueprint_id` BIGINT UNSIGNED NOT NULL,
    `account_id` INT NOT NULL,
    `character_id` BIGINT NOT NULL,
    `vote_day` INT UNSIGNED NOT NULL,
    PRIMARY KEY (`blueprint_id`, `account_id`),
    KEY `account_day` (`account_id`, `vote_day`)
);

-- reputation = total. pending = earned from votes but not yet counted towards the rank achievements (the owner was
-- offline). seeded = the missions completed before this table existed are included.
CREATE TABLE IF NOT EXISTS `character_reputation` (
    `character_id` BIGINT NOT NULL PRIMARY KEY,
    `reputation` BIGINT UNSIGNED NOT NULL DEFAULT 0,
    `pending` INT UNSIGNED NOT NULL DEFAULT 0,
    `seeded` BOOLEAN NOT NULL DEFAULT FALSE
);
