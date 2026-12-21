# DJ-06: run the DJ window from a MIDI controller or the keyboard

Approved in conversation on 2026-12-21.

**Intent.** Play the decks without the mouse, including every control added in DJ-07 to DJ-10.

**Goals**
- MIDI learn: press Learn, click a DJ control, move a knob or hit a pad. Right-click (while learning) removes it.
- No jumps: a knob does nothing until it reaches the on-screen value.
- A starter layout for the owner's Akai MPK mini IV, with a Deck A / Deck B switch; every mapping can be changed.
- Keyboard shortcuts, Deck A on the left of the keyboard and Deck B on the right, only while the DJ window is in front.
- Mappings saved for the user, not inside a project.

**Not in this version:** DJ-controller hardware layouts (no hardware to test), relative-encoder mode, LED feedback, editing the keyboard shortcuts.

**Approaches**
1. *Controls drive the on-screen controls* (chosen). MIDI and keys press the same buttons and move the same sliders as the mouse, so behaviour and display cannot drift. Needs the DJ window open.
2. Controls send engine commands directly. Works with the window closed, but duplicates each control's logic (Match, Clear, range, crossfader side) and the screen goes stale.

**Constraints**
- The app already owns the MIDI ports (Devices view). The DJ window gets its events from that one input, not by opening ports again.
- A pad or knob mapped to a DJ control must not also play or move anything in the studio while the DJ window is open.
- The audio thread stays allocation- and lock-free.
