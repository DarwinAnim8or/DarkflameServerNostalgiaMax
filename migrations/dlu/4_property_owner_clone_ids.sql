-- Plain launchpads used to send everyone to clone 0 of a property map (alpha AG pad -> 1250), so the first
-- character to claim owned clone 0 and nobody else could claim. Launches now go to the character's own
-- prop_clone_id; move properties claimed on clone 0 to their owner's clone so the owner still finds them.
UPDATE properties p
JOIN charinfo c ON c.id = p.owner_id
SET p.clone_id = c.prop_clone_id
WHERE p.clone_id = 0
  AND NOT EXISTS (
    SELECT 1 FROM (SELECT DISTINCT template_id, clone_id FROM properties) q
    WHERE q.template_id = p.template_id AND q.clone_id = c.prop_clone_id
  );
