roadmap-id: T2-01
roadmap: Quick resynthesis from Session clips and Song audio: a new Channel Rack channel shares the clip's decoded audio, with its pitch measured and resynthesis on, in one Undo step (no format change, Windows listening pending)
checklist-id: INST-07
checklist: Quick resynthesis to Channel Rack (Session audio clips and Song audio sources) adds a sampler channel sharing the decoded audio, measures the pitch and harmonics at 30% of the audio (then the middle, then near the start) and turns resynthesis on, as one Undo step; audio with no clear pitch, or longer than a minute, or not decoded, changes nothing and says why. SessionViewTests and TimelineViewTests; Windows listening pending.
