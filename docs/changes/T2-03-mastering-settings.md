roadmap-id: T2-03
roadmap: the mastering target, strength, compressor character, reference level and reference track are saved with the project (format 140, `SetMasteringSettings`)
checklist-id: FINISH-02
checklist: The mastering assistant's settings are saved with the project and each change is one Undo step. Opening a project or Undo reads its reference track again; a missing file is reported and its path kept. The reference audio is not copied into the project, so Save portable does not include it. CommandEngineTests, SessionProjectTests and PluginPanelTests cover the settings; the reference reload has no automated test.
