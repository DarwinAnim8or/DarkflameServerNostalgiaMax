BEGIN TRANSACTION;

-- Tiki heads puzzle in the restored GF tiki area (zone 1304). The alpha database has rows for these scripts, but their
-- names are empty. 881 = the choice builds (LOT 6462), 880 = the heads they build (LOT 6491, 6492, 6493).
UPDATE ScriptComponent SET script_name = 'scripts\ai\GF\CHOICEBUILD_TIKI_OBJECT.lua' WHERE id = 881;
UPDATE ScriptComponent SET script_name = 'scripts\ai\GF\L_GF_TIKI_QUICKBUILD.lua' WHERE id = 880;

COMMIT;
