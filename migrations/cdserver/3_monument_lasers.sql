BEGIN TRANSACTION;

-- Alpha AG monument laser guns: attach AgMonumentLaserServer (C++ name in CppScripts.cpp).
-- Objects: 5630 "AG - Monument Laser Gun", 6294 "AG - Monument Laser Gun Green", 6295 "AG - Monument Laser Gun Orange".
INSERT INTO ScriptComponent (id, script_name, client_script_name) VALUES (1068, 'scripts\02_server\Map\AG\L_AG_MONUMENT_LASER_SERVER.lua', NULL);
INSERT INTO ComponentsRegistry (id, component_type, component_id) VALUES (5630, 5, 1068);
INSERT INTO ComponentsRegistry (id, component_type, component_id) VALUES (6294, 5, 1068);
INSERT INTO ComponentsRegistry (id, component_type, component_id) VALUES (6295, 5, 1068);

COMMIT;
