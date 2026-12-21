roadmap-id: T2-03
roadmap: Song export can normalize to -14, -16, -18 or -23 LUFS under a -1 dBTP true peak ceiling (format 142, `loudnessTarget`); manual and Windows listening checks cover mastering
checklist-id: FINISH-02
checklist: Export's Normalize list offers loudness targets. One gain is applied to the whole render, capped at -1 dBTP with nothing limited, and the export message says when the target was not reached. ExportFormatTests, CommandEngineTests and SessionProjectTests cover it; the dialog and the message have no automated test, and listening checks on hardware are not done.
