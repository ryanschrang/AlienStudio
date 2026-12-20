roadmap-id: T1-09
roadmap: PARITY-38 part 3 - ARA2 host design and document model

Adds `docs/ARA2_HOST_DESIGN.md` (SDK licence and JUCE host support checked, Song-to-ARA mapping, update plan, how it
runs in the sandbox, parts 1-8) and the first part: `src/AraDocumentModel.h`, which builds the ARA document (sources,
modifications, sequences, playback regions, tempo and meter) from a Song and diffs two documents into ordered
create/update/destroy steps. `AraDocumentModelTests` covers the mapping, the exclusions and the diff. No ARA SDK yet.
