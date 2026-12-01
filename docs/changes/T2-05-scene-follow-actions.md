roadmap-id: T2-05
roadmap: Scene follow actions: after 1 to 64 bars a scene launches the next, previous, first, last or any other scene, or stops every clip, starting exactly on the bar (format 47, Windows live checks pending)
checklist-id: LIVE-05
checklist: A scene's menu sets its follow action (none, next, previous, first, last, any other scene or stop all clips) and after how many bars, one Undo step each (SetSceneFollowAction); it moves, duplicates and saves with the scene (format 47). The engine reports where each scene launch starts, and the controller asks for the follow scene in the last launch window so it starts exactly on the bar (tested through the real engine). Windows live checks are pending.
