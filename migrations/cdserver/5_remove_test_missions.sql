BEGIN TRANSACTION;

-- Leftover alpha test missions:
--  466 "Test mission Ian Hall": an achievement (isMission 0) whose only task has targetValue 0, so every player
--      completes it at once and gets the "test succeed" popup.
--  464 "Test delivery": a test delivery mission offered by LOT 6985 with the same "test succeed" text.
DELETE FROM MissionTasks WHERE id IN (464, 466);
DELETE FROM Missions WHERE id IN (464, 466);

COMMIT;
