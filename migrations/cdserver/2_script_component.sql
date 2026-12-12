-- Alpha (0.179.12) CDServer: point alpha script components at the live server scripts that
-- CppScripts.cpp implements, for the objects whose alpha server script has no C++ port.
-- Only script_name matters: the client reads client_script_name from its own ivantest.xml.
-- The upstream DLU version of this file targeted live ids; most of its rows matched nothing in
-- alpha and some moved working alpha scripts (SG cannon, Darkling Spiderling) onto no script.
BEGIN TRANSACTION;

-- 3297 AG - Course Cancel Trigger; alpha: scripts\ai\AG\L_TRIGGER_AG_COURSE_CANCEL.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\AG\L__AG_MONUMENT_RACE_CANCEL.lua' WHERE id = 379;
-- 3298 AG - Course Goal Trigger; alpha: scripts\ai\AG\L_TRIGGER_AG_COURSE_GOAL.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\AG\L__AG_MONUMENT_RACE_GOAL.lua' WHERE id = 380;
-- 3495 HF - Treasure Node Cylinder; alpha: scripts\ai\PETS\PET_TREASURE_NODE.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\PET_DIG_SERVER.lua' WHERE id = 452;
-- 3646 ZP - Flower; alpha: scripts\ai\YRK\L_FLOWER.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_GROWING_FLOWER_SERVER.lua' WHERE id = 544;
-- 4894 GF - Explosive Crate, 5838 GF - Exploding Enemy Crate, 7844 GF - Explosive Crate 2; alpha: scripts\ai\GF\L_BOMB_CRATE.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_EXPLODING_ASSET.lua' WHERE id = 688;
-- 3724 AG - Pirate Picnicker; alpha: (none)
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\AG\L_NPC_PIRATE_SERVER.lua' WHERE id = 729;
-- 5009 AG - Cowboy Picnicker; alpha: (none)
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\AG\L_NPC_COWBOY_SERVER.lua' WHERE id = 741;
-- 6418 OLD - Darkling Survival, 6351 AG - Survival Darkling, 8088 AG - Survival Darkling Lvl 2; alpha: scripts\ai\AG\Survival\L_AG_SURVIVAL_STROMBIE.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Enemy\Survival\L_AG_SURVIVAL_STROMBIE.lua' WHERE id = 846;
-- 6412 AG - Choice Build Buff Station; alpha: scripts\ai\AG\L_AG_BUFF_STATION.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Objects\L_BUFF_STATION_SERVER.lua' WHERE id = 867;
-- 6454 AG - Darkling Spider Survival, 8096 AG - Darkling Spider Survival Lvl 2, 8097 AG - Darkling Spider Survival Lvl 3; alpha: scripts\ai\AG\Survival\L_AG_SURVIVAL_DARK_SPIDERLING.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Enemy\Survival\L_AG_SURVIVAL_DARK_SPIDERLING.lua' WHERE id = 878;
-- 6563 Darkling Mech for Instance, 6668 AG - Darkling Mech Survival, 8090 AG - Darkling Mech Survival Lvl 2; alpha: scripts\ai\AG\Survival\L_AG_SURVIVAL_DARKLING_MECH.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Enemy\Survival\L_AG_SURVIVAL_DARKLING_MECH.lua' WHERE id = 901;
-- 6685 GF - Siren, 6686 GF - Headless Siren; alpha: scripts\ai\GF\L_GF_SIREN.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_QB_ENEMY_STUNNER.lua' WHERE id = 929;
-- 6806 GF - Darkling Ape; alpha: scripts\ai\GF\L_GF_DARKLING_APE.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Enemy\General\L_BASE_ENEMY_APE.lua' WHERE id = 940;
-- 6511 GF Tiki Torch; alpha: scripts\ai\GF\L_GF_TORCH.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\GF\L_GF_TORCH.lua' WHERE id = 946;
-- 6842 AG - Spaceship Binoculars; alpha: scripts\ai\L_BINOCULARS.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_BINOCULARS.lua' WHERE id = 952;
-- 6958 GF - Binoculars; alpha: scripts\ai\L_BINOCULARS.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_BINOCULARS.lua' WHERE id = 975;
-- 6714 GF - Pirate QB Crows Nest; alpha: scripts\ai\GF\L_MAST_TELEPORT.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\GF\L_MAST_TELEPORT.lua' WHERE id = 978;
-- 6700 Binoculars; alpha: scripts\ai\L_BINOCULARS.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_BINOCULARS.lua' WHERE id = 1002;
-- 7328 PR - Hydrant Broken; alpha: scripts\ai\PETS\L_HYDRANT_BROKEN.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\map\PR\L_HYDRANT_BROKEN.lua' WHERE id = 1011;
-- 7410 GF - Treasure Node Flag; alpha: scripts\ai\GF\L_GF_PET_TREASURE_NODE.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\PET_DIG_SERVER.lua' WHERE id = 1014;
-- 7559 AG - Treasure Node Bouncer; alpha: scripts\ai\AG\L_AG_PET_TREASURE_BOUNCER.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\PET_DIG_SERVER.lua' WHERE id = 1016;
-- 7549 Ape Smashing Anchor QB; alpha: scripts\ai\GF\L_GF_APE_SMASHING_QB.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Enemy\General\L_GF_APE_SMASHING_QB.lua' WHERE id = 1017;
-- 7607 PR - Binoculars, 6707 Divided Ravine and Landing 05; alpha: scripts\ai\L_BINOCULARS.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_BINOCULARS.lua' WHERE id = 1020;
-- 7608 NS - Binoculars; alpha: scripts\ai\L_BINOCULARS.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_BINOCULARS.lua' WHERE id = 1021;
-- 7612 PR - Treasure Node Cylinder; alpha: scripts\ai\PETS\PR_TREASURE_NODE.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\PET_DIG_SERVER.lua' WHERE id = 1022;
-- 8047 TEST NS Skunk enemy, 3261 Skunk Pet; alpha: scripts\ai\PETS\PET_SKUNK.lua
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Pets\L_DAMAGING_PET.lua' WHERE id = 1049;
-- 8294 Story Plaque B, 8297 Story Plaque C, 8139 Story Plaque; alpha: (none)
UPDATE ScriptComponent SET script_name = 'scripts\02_server\Map\General\L_STORY_BOX_INTERACT_SERVER.lua' WHERE id = 1054;

COMMIT;
