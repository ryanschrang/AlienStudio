id: REQ-29
kind: feature
title: Channel Rack plugin channels have their own macros (engine and commands)
status: partial
tests: CommandEngineTests, SessionProjectTests

Each Channel Rack channel with a plugin instrument has eight macros of its own, driven by the same commands as rack
macros with stage `channel` (values, mapping, LFO, follower, note envelope, variations). Copying a channel copies them;
choosing another plugin starts them fresh. Saved in the project (format 139).

Limits: no on-screen controls yet (next part); no Song automation lanes for channel macros.
