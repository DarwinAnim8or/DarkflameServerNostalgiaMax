BEGIN TRANSACTION;

-- Mission 381 "Secret Entrance" has all of Renee's offer, in-progress and turn-in lines, but offer_objectID is -1 and
-- target_objectID is empty, so nobody gives it. Renee (LOT 6236) offers it after 380 and takes the hand-in.
-- The client reads this from res/ivantest.xml; tools/patch_gf_secret_entrance.py makes the same change there.
UPDATE Missions SET offer_objectID = 6236, target_objectID = 6236 WHERE id = 381;

-- Precondition 30 locks both GF survival entrances (the Battle Trench skull, LOT 6708, and the waves instancer
-- trigger) and nothing else. It asks for 380 "Find Renee"; the alpha's own L_GF_WAVES_INSTANCER_CLIENT.lua
-- names 381 completed, so ask for that.
UPDATE Preconditions SET targetLOT = '381' WHERE id = 30;

-- The turn-in line still told players to stand on the pedestal; the idol is used now.
UPDATE MissionText SET ready_to_complete = 'Nice work. Use that Idol to play a Survival game. (Interact with the idol)' WHERE id = 381;

COMMIT;
