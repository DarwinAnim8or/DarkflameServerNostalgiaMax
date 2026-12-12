BEGIN TRANSACTION;

-- LOT 8305 "GF Survival Zone Control Object" (zone control of 1301 nd_gf_survival_battle) points at script
-- component 882, scripts\zone\AG\L_ZONE_AG_SURVIVAL.lua, so GF survival ran the AG survival script: AG constants
-- and the AG return point (the exit sent players to Avant Gardens). ZoneTable row 1301 names 958,
-- scripts\zone\GF\L_ZONE_GF_SURVIVAL_INSTANCE.lua (ZoneGfSurvival). Both have the same client script, so this
-- only changes the server side.
UPDATE ComponentsRegistry SET component_id = 958 WHERE id = 8305 AND component_type = 5;

COMMIT;
