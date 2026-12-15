# Recording-device path marks

`graphics.device.marks` contains ordered records produced by `fill`, `eofill`
and `stroke`. Each record has an `operation` and an independent `state`
snapshot without a device reference. Paths are in device space; the state also
retains the CTM, clipping state, color and stroke parameters. A consumer must
apply the nonzero rule for `fill`, the even-odd rule for `eofill`, implicitly
close open subpaths for either fill, and interpret the stroke parameters and
CTM when processing `stroke`. These are deferred drawing operations, not pixels.

The `clip` field is an ordered list of intersections. Each entry contains a
device-space `path` and a `rule` of `nonzero` or `evenodd`. A consumer must
intersect the filled area of every entry, implicitly closing open subpaths.
An empty list denotes the recording device's unbounded initial clip; an entry
with an empty path denotes an empty region. Each path and each mark is an
independent snapshot, so later path and clipping changes do not alter it.

The current C++ `evaluate` API does not expose marks, and the recording device
does not rasterize or establish a physical page boundary. Materializing a
clipping intersection as a boundary path for `clippath`, stroke outlines, and a
complete graphics-state implementation remain separate
work. The arc operators approximate their arcs with cubic segments of at most
90 degrees and limit one operation to 4096 segments.
