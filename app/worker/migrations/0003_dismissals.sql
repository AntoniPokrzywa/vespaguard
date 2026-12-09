-- "Taking care of it" is gone: swiping now simply closes the current alarm for everyone.
-- One row = the hive's current alarm was closed (by user_id, at ts). Cleared when a new alarm starts
-- or the node sends alert:false, so the next alarm shows up again.
ALTER TABLE claims RENAME TO dismissals;
