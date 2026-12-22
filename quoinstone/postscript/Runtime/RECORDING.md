# Recording-device path marks

`graphics.device.marks` contains ordered records produced by graphics painting
and Type 3 glyph procedures. Each record has an `operation` and an independent `state`
snapshot without a device reference. Paths are in device space; the state also
retains the CTM, clipping state, color and stroke parameters. A consumer must
apply the nonzero rule for `fill`, the even-odd rule for `eofill`, implicitly
close open subpaths for either fill, and interpret the stroke parameters and
CTM when processing `stroke`. These are deferred drawing operations, not pixels.

The `clip` field is an ordered list of intersections over the device's initial
clip. The recording page device's initial clip is its `PageSize` rectangle.
Each entry contains a device-space `path` and a `rule` of `nonzero` or
`evenodd`. An entry with an empty path denotes an empty region. Each path and
mark is an independent snapshot, so later path and clipping changes do not
alter it. `setdash` retains its operand array for `currentdash` and stores a
separate copy of the pen's dash lengths. Editing the array changes what
`currentdash` exposes; call `setdash` again to change how strokes are painted.

`showpage` and `copypage` send snapshots to a host session's
[`OutputSink`](OUTPUT.md), or collect them in `graphics.device.pages` when the
Lua recording device is run independently. The device uses LanguageLevel 3
`copypage` behavior. `nulldevice`
discards marks. A tiling pattern's paint procedure records one cell in
`pattern_cell`; the consumer must repeat and clip that cell. Shading records
carry the validated parameters, and halftone settings are retained in the
mark's graphics state.

Supply an output sink when creating a [C++ session](../docs/session.md) to
receive these records. The recording device
does not rasterize shadings, patterns, or pages. `clippath` decomposes
intersections into polygons, and `strokepath` flattens curves for outlining.
The arc operators approximate arcs with cubic segments of at most 90 degrees
and limit one operation to 4096 segments.
