# Frooty

Frooty is a typed, finite live and virtual event schedule DSL. A program consists of
`run MILLISECONDS;`, optional `policy fifo|priority|shortest|synth;`,
`timer NAME after|every MILLISECONDS priority SIGNED_INTEGER emit NAME;`, and
`prefer NAME NAME;` statements for synthesized policies. `#` introduces a
line comment. Milliseconds and priority magnitudes must be at most 10^9.
`after` is one-shot (including time zero); `every` is periodic and positive.
Events through the inclusive run horizon are dispatched with LibEvt virtual
time or a selected live backend. Equal-time events follow declaration order on ties. `priority`
orders larger priorities first; `shortest` orders shorter intervals first.

`policy synth` generates an actual Henpeck SyGuS query over the integer rank
function with four productions `p`, `d`, `(- p)`, `(- d)`. Every preference
imposes a strict rank inequality on the named timers' static priority and
interval attributes. CEGIS searches the grammar and returns a checked proof.
The SDK serializes this proof and separately replays it against the exact
reconstructed query and selected grammar candidate before execution. An
infeasible preference set is an error, not an arbitrary fallback.

The proof covers only those explicit ranking inequalities. It is not a
proof of real-time schedulability, latency, liveness, arbitrary code safety,
or fairness. The runtime schedules a single outstanding timer for each successive timestamp,
with a stable sorted bucket of emissions, over a bounded finite horizon.
Live execution can be late; the event reports the planned time and the handler
receives the observed elapsed time. Arbitrary I/O declarations, dynamic
dispatch synthesis and asynchronous handler composition are not part of this DSL
profile. `Limits` bounds source, timers, preferences,
and concrete event count. Fixed policies require no proof.

C++ SDK: `#include <libevt/frooty.hpp>`; `parse`, `compile`, `verify`, and
`run` accept owned typed `LoopIR` and `PolicyProof` values. Link
`LibEvt::frooty`. CLI: `frooty examples/timers.frooty`.

### CLI and program artifacts

```sh
frooty --proof-out schedule.policy examples/timers.frooty
frooty --backend native --proof-in schedule.policy examples/timers.frooty
frooty --backend uv --proof-in schedule.policy examples/timers.frooty
```

`FROOTY1` is a bounded length-prefixed policy artifact containing the exact
query, selected grammar candidate ID and genuine Henpeck certificate.
The loader replays the proof against the supplied source before execution.
The native SDK exposes `serialize` and `deserialize` in addition to
`parse`, `compile`, `verify`, `run` and `execute`.
`execute` accepts a backend and optional callback; `Routes` maps each
named emission to a native callback. It rejects duplicate or unbound routes.

### Extens1bl script routes

Build with `-DLIBEVT_WITH_EXTENS1BL=ON` to enable the optional adapter.
All named emissions must be bound when CLI script routing is enabled:

```sh
frooty --route slow ccamr examples/route.lua --route tick lazuli examples/route.rb examples/timers.frooty
```

Link `LibEvt::frooty_scripts` and include `<libevt/frooty_extens1bl.hpp>`
for the SDK. `script_handler` maps a CCAMR, Lazuli or Xtl program to
a native `Handler`. Each event creates a fresh Extens1bl session and
exposes `frooty.timer`, `frooty.payload`, `frooty.scheduled`,
`frooty.observed` and `frooty.publish(string)`. Output publications
are buffered and handed to the native sink only after a successful script
evaluation. Callback failure aborts the event dispatch. The adapter limits
transport/callback use but cannot bound a script looping internally: use
trusted scripts or an externally isolated process.
