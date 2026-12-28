BEGIN TRANSACTION;

-- Gnarled Forest with the cut tiki area put back (res/maps/Max/tiki_restored). A copy of zone 1300 with its own id, so
-- the live Gnarled Forest stays as it is. The client reads this from res/ivantest.xml; tools/patch_gf_tiki_zone.py
-- adds the same row there.
DELETE FROM ZoneTable WHERE zoneID = 1304;
INSERT INTO ZoneTable (zoneID, zoneName, scriptID, ghostdistance, population_soft_cap, population_hard_cap, DisplayDescription)
VALUES (1304, 'Max/tiki_restored/nd_gnarled_forest.luz', 852, 200, 50, 60, 'Gnarled Forest (Tiki Restored)');

COMMIT;
