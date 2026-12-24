roadmap-id: PARITY-38
roadmap: audio clips that an ARA plug-in renders now keep their clip gain, fades, crossfade fade-in and volume and pan envelopes, and play at the same level as other audio clips (they played 6 dB louder); no format change. Not tried with a commercial ARA plug-in
checklist-id: PARITY-38
checklist: ARA clip levels (no format change): the host sends each rendered region's level curve with the ARA document and the sandbox worker applies it (`AraCoordinator.h`, `AraWire.h`). SandboxAraTests cover the base level, gain, pan, a fade-in and its removal with the ARA SDK test plug-in. Where two ARA-rendered clips crossfade, the outgoing clip's tail is not played.
