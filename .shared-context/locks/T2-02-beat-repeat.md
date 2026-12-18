id: T2-02
agent: grok
paths: src/StockDsp.h, src/StockEffects.h, src/StockEffectEditors.h, tests/StockDspTests.cpp, tests/StockEffectsTests.cpp
intent: append Alien Beat Repeat stock effect after Cabinet/Amp (catalog[27])
expires: 2026-12-19T06:48:22Z
updated: 2026-12-18T07:10:00Z
pr: https://github.com/ryanschrang/AlienStudio/pull/879
cloud-agent: bc-1d20b66b-9d67-5f81-97d3-a8fc85e6a243
notes: advisory only; stale locks expected. Soft-release #875 may delete T2-02-cabinet-amp lock; this lock is Beat Repeat only.
