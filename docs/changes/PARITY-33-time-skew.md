# PARITY-33 part 4: Time skew for automation

In the Song automation editor, the **Tools** menu has a new **Time skew (bend the timing)** submenu: Earlier (strong), Earlier,
Later, Later (strong). It bends when the points of the range happen without moving the ends of the range. A point a share `along`
of the way through the range moves to the share `along ^ power`: a power above 1 pulls the points toward the start, below 1 pushes
them toward the end. Values, curves and handles are untouched, so each segment keeps its shape and takes more or less time. The
range is the loop range when the loop is on, otherwise the whole lane. One Undo step ("Skew automation timing") through
`WriteAutomationLane`; no file format change, no new command.

- `src/AutomationTools.h`: `automation_tools::skew(points, from, to, power)`. Two points that land on one tick keep the first. A
  power that is not above 0 or not a number, or a range with no length, changes nothing.
- `src/TimelineView.h`: the menu entries (ids 150 to 153) and `skewPowers`.

## Tests
`tests/AutomationToolsTests.h`: ends stay put; points move earlier or later by the power; values unchanged; a power of 1 or an
unusable power is a no-op; ticks stay strictly rising for several powers; colliding points keep the first; the skewed range is
written to the lane, stays a valid project, and one Undo restores it.

## Not verified
The menu was compiled, not clicked in the running app.
