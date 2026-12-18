# Session performance
## Launch clips and scenes
![Session grid with scene launch, capture, clip import and edit actions.](screenshots/session.png)
A track owns its instrument/audio and mixer routing; a scene groups a slot across tracks. The supported build has room for 32 tracks and 64 scenes. Add tracks or scenes as needed.
1. Select a cell; Edit clip creates or edits MIDI, and Import audio loads recorded sound.
2. Click an existing clip to launch it, or a scene heading to launch the scene.
3. Choose launch quantization; Bar queues a change at the next bar.
4. Right-click clips, track or scene names for contextual options. Use Stop all to stop the performance.

## Follow, capture and record to Song
Scene follow actions choose what launches after a configured duration. In scene settings choose an action and timing, including alternative actions/probabilities where exposed. Test several transitions. Scene fractional tempo support (#843) makes more precise launch tempo values possible.

Capture scene preserves the currently playing combination. Capture linked offers linked capture. Record to Song captures a performance for arrangement editing. Mixer crossfader A/B assignments allow transitions between groups of tracks.

Loop recording, fixed-length recording and overdub workflows support repeated takes. Confirm destination, duration and arm state, then use the relevant take/comp workflow when recording alternatives.

## Hardware scene launch
Open Pad Bank, set Session clips mode, choose the target track and bank, or Use selected clip to start at the selected cell. Learn a note from a hardware controller if its layout differs. A physical pad now triggers the same clip-launch path as the corresponding virtual pad. Launch quantization explains a queued delay at a bar boundary.

Launchpad X has a dedicated surface setup; APC Mini MK2 and Launchpad layouts are among the starter pad mappings. Separate DAW control ports from ordinary playable MIDI inputs.
