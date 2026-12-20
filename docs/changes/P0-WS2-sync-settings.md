checklist-id: SYNC-01
checklist: Project sync source (P0 WS-2): the Sync dropdown runs SetSyncSource, one Undo step, saved with the project (format 132; absent means the internal clock) and restored on open and on undo. SessionProjectTests (syncSourceFormatTests) and CommandEngineTests (syncSourceCommandChecks) cover it; not tried against a real clock, Link peer or MTC source.
