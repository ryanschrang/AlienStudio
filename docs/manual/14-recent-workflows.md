# Recent editing and workflow additions
## Arrangement and file operations
The following are recently merged in the December snapshot. An individual feature may still have unverified musical behavior or limits.

**Split stereo to mono (#853).** Select a stereo Song audio clip and its split command. Two mono tracks are placed hard left and right; the source is muted. Existing effects and automation are not copied. Listen before removing the original.

**Track import (#859).** File > Import tracks from project... reads selected tracks from another saved project as one undoable operation. It imports track names/colors, mixer strip, Session/Song clips, drum pads, instrument/FX racks and group buses where capacity permits. It excludes patterns, returns/VCAs, automation, track folders and sidechain inputs. Send amounts are reset. Unfreeze source tracks first.

**Track notes and markers (#865).** Open a Session track menu or Song track header to enter notes. A Song marker has Note... in its menu; a dot/tooltip indicates text. Add a marker first for a bare Song position. Notes can be up to 2,000 characters and are saved. Returns, buses and clips do not have that note feature.

**Audio quantize (#876).** In a warped audio clip menu choose Quantize audio to grid (from transients). The tool detects transients and moves warp markers toward the grid without changing the original file or clip ends. It is a single undo step. Hearing real loops and selected-range-only editing remain pending.

## MIDI and instrument editing
**MIDI effect plugin (#856).** Devices > Use as MIDI effect enables one third-party MIDI effect for a track before its plugin instrument and layers. It runs in-process; this slice does not automate its parameters or affect built-in sounds. Tests used a stand-in transposing plugin.

**Multiple controller lanes (#854).** In Piano Roll, open Lane below the notes > Add lane to display up to four controller lanes at once. The selected lanes are local UI state and are not saved into the project.

**Articulations (#862).** The Piano Roll Articulation menu lets tracks maintain named key switches. Assign one to a note, and supported plugin playback, MIDI output and MIDI export send the switch before the first relevant note. Built-in instruments ignore articulation switches. Vendor articulation-map import remains open.

**Drum sample stretch (#863).** Pad sound can preserve length while tuning and stretch a pad to 50–200% of its length. The first render of a setting can briefly pause the UI. Streamed samples currently play unchanged; drum-pad processing is available for in-memory sources. Listen to the result.

**Step recording (#852).** Edit > Step recording writes a one-snap note/chord and advances the cursor. Right inserts a rest, Left moves back. This offers a precise alternative to real-time capture.

## Mixing and plugin management
**Solo dim (#850).** The Master strip's Solo selector offers mute, -12, -18, -24 dB for the non-soloed tracks. The dim level is a local monitoring setting and does not affect export.

**Linked parameters (#855).** A track folder can link parameters. Manually adjusting a plugin on one track adjusts the same parameter on the matching plugin/rack position on other linked tracks. Automation, bypass, presets and controller mappings remain independent.

**Open with plugins off (#850).** File > Open project with plugins off... keeps saved third-party plugin state while leaving processors unloaded. File > Load switched-off plugins restores them when ready. Stock effects continue to load. An export with plugins off excludes the switched-off processors.

**Plugin rename (#871).** The plugin panel's Rename... changes an instance's user label, with one undo step and no reload. It is stored with the project and reflected in rack/fault descriptions. Instrument layers and pad inserts are outside the initial rename feature.

**Editor tabs (#867).** Enable the relevant Appearance option to group plugin editors into one tabbed window. The front editor determines the size; Close tab closes it. Sandboxed editors keep separate windows. Real third-party editors still require acceptance.

**CPU and latency (#874).** Mixer track strips show the smoothed CPU share and added plugin delay when a track has a plugin. Bus, return, master and pad-insert readouts are outside this initial slice.

**Reduced reload interruption (#860).** Changed Session racks are reloaded instead of every project plugin. Audio still pauses during a changed-rack load; Channel Rack instruments have separate reload behavior.

## Interface preferences and current status
**Colour tracks by name (#864).** The Session track menu assigns colors by common English words such as kick, snare, bass, vocal and synth. A separate optional setting applies a color on rename when the track still has its default position color. The keyword list is fixed. Use Undo to restore earlier colors.

**Wheel control lock (#866).** In Appearance, Mouse wheel moves faders and knobs controls whether these controls respond to the wheel. Off preserves normal scrolling and zooming in lists, Piano Roll, Song and waveforms.

**Curved ramps and automation (#902/#901).** The Song tempo-ramp menu offers Straight, Ease in/out and S-curve. The automation tools add Flip, Reverse and Tilt. These changes are undoable and covered by focused code tests; native listening/interaction remains pending.

**Follower controls (#903).** Rack macro menu offers Response curve and Threshold selections to shape an envelope follower. Choose a curve/threshold and test modulation against an audio loop.

See the change register for the full comparison interval. This chapter summarizes user-facing workflow changes in the latest merged sequence. Physical hardware, real plugin editors and native listening checks remain distinct from automated tests.
