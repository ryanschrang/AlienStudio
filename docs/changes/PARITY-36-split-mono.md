roadmap-id: PARITY-36
roadmap: Split mono export: the Channels list in the Song export dialog offers "Split mono (left and right files)", which writes "<name>-L" and "<name>-R" in a new folder in place of the stereo file (no format change, no listening check)
checklist-id: ARR-01
checklist: PARITY-36: Split mono export writes the left and right channels as two one-channel files in the chosen lossless format, sample for sample from the stereo render, in a new folder; it is refused with mono, tags, compressed copies, stems, freezes and consolidation (WavExport.h splitIntoMonoFiles, ExportFormatTests).
