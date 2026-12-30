-- AI review of public properties, written by NexusDashboard-Alpha's property job (app/property_review.py).
-- verdict: 'clean', 'flagged' or 'review' (a moderator has to look). The world server does not read these tables; it
-- only follows properties.mod_approved, which the job changes when PROPERTY_AI_AUTO_APPROVE is on.

-- One row per brick-built model. lxfml_hash is the SHA-1 of ugc.lxfml: a model edited later is checked again, one that
-- has not changed never is.
CREATE TABLE IF NOT EXISTS `property_model_reviews` (
    `ugc_id` BIGINT NOT NULL PRIMARY KEY,
    `lxfml_hash` CHAR(40) NOT NULL,
    `verdict` VARCHAR(16) NOT NULL,
    `reason` TEXT NOT NULL,
    `checked_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);

-- One row per public property: how its models look together, plus its name and description. layout_hash covers what
-- was judged (texts, models, positions, behaviors); when it no longer matches, the property is checked again.
CREATE TABLE IF NOT EXISTS `property_reviews` (
    `property_id` BIGINT NOT NULL PRIMARY KEY,
    `layout_hash` CHAR(40) NOT NULL,
    `verdict` VARCHAR(16) NOT NULL,
    `reason` TEXT NOT NULL,
    `checked_at` TIMESTAMP NOT NULL DEFAULT CURRENT_TIMESTAMP
);

-- The world server stored this text as the "rejection reason" of an approved property, which reads as a rejection.
UPDATE `properties` SET `rejection_reason` = '' WHERE `rejection_reason` = 'Property approved!';
