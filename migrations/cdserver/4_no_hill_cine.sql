BEGIN TRANSACTION;

-- Mission 111 "Retrieve a Frisbee" (Coalessa, Pet Ranch): on accept, live plays the Hill_Cine camera path.
-- The alpha client never hands control back after it and the UI stays locked until a restart, so drop it.
-- The client reads this from res/ivantest.xml (MissionText row 111), which has the same change; this keeps
-- CDServer.sqlite in step with it.
UPDATE MissionText SET CinematicAccepted = NULL WHERE id = 111;

COMMIT;
