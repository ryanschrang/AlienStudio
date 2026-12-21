id: REQ-29
kind: feature
title: Note envelope on a rack macro
status: partial
tests: PluginAutomationPlaybackTests, CommandEngineTests

A macro's menu has **Note envelope**: notes on a chosen Session track start an attack, decay, sustain and release that
moves the macro, and so every parameter mapped to it. "Modulate (last touched)" can attach one straight from a plug-in's
parameter. Saved in the project (format 138); command `SetMacroEnvelope`.

Limits: one level update per audio block; the source is a Session track (not a Channel Rack channel, return or master);
a frozen source track starts no envelope; drum pad preview clicks do not count; at most 64 envelopes run at once.
