-- Brick-built models (LOT 14) placed on properties were saved without their blueprint ID, so they came back empty.
-- Their row ID is the blueprint's object ID, whose low 32 bits are ugc.id.
UPDATE properties_contents pc
JOIN ugc u ON u.id = (pc.id & 4294967295)
SET pc.ugc_id = u.id
WHERE pc.lot = 14 AND pc.ugc_id IS NULL;
