roadmap-id: T1-12
roadmap: Choosing "Windows Audio" or "Windows Audio (Low Latency Mode)" no longer leaves the app "Not responding" for over a minute (79 s to 7 s on the machine it was measured on): JUCE's search through 64 channel counts is skipped in shared modes (`tools/patch_juce.cmake`). Exclusive mode and ASIO are unchanged; not tried on other hardware.
