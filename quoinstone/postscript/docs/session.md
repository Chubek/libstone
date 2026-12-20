# Stateful PostScript sessions

`<postscript/session.hpp>` exposes `quoinstone::postscript::Session`. Each
`session.evaluate(source)` submits a complete PostScript input and returns
the current operand stack (bottom first), an error name, a zero-based byte
offset within that submission on error, and raw guest stdout in
`Result::stdout_bytes`.

```cpp
#include <postscript/session.hpp>

quoinstone::postscript::Session session;
session.evaluate("/square { dup mul } def 9");
auto result = session.evaluate("square"); // stack == "81"
auto printed = session.evaluate("(hello\\000world) print"); // 11 stdout bytes
```

Stdout is separate from the stack and from recorded pages. `print`,
`printobject`, and writes to `(%stdout) (w) file` append bytes in execution
order. Output up to a later error is still returned, and each submission
captures its own bytes. The capture accepts up to 1 MiB per submission; a
write that would exceed the limit fails with `limitcheck` without adding
partial bytes. `flush` introduces no delay: bytes are captured as they are
written and made available to the caller when `evaluate` returns.
`file` supports only the writable `%stdout` device and cannot open host files.
The `quoin-ps` stack driver writes guest stdout before its stack display, with
no added stack line when guest bytes were emitted and the stack is empty.

The operand stack, dictionary stack and definitions, graphics state and
current path are retained. The next submission starts with no unfinished
execution frames. A PostScript error stops the submission; effects up to
that point remain, subject to the error behavior of the failing operator.
Unmatched delimiters produce errors rather than causing the next submission
to continue parsing the same object. Top-level `stop` and `quit` terminate
the current submission. `reset()` recreates the VM with the same options.

`collect_garbage()` runs a full collection on an idle session and returns the
number of CCAMR heap objects reclaimed. Reachable PostScript objects, saved VM
state, and device state survive collection. The session already collects
automatically; the explicit call lets embedders schedule a collection between
submissions. It cannot be called from an output callback.
Input larger than 1 MiB is rejected before execution without changing the VM.
If CCAMR's emergency instruction ceiling interrupts the VM, `evaluate`
returns `limitcheck` and the next submission starts with fresh state.
Other unexpected CCAMR execution failures throw and discard the VM as well.

An optional `OperatorRegistry` is read at construction; later changes do
not affect the session, and resetting the session uses the same operators.
An optional `SessionOptions::resources` catalog supplies named resource and
Type 3 font descriptions. See the [catalog format](../Runtime/FONT-RESOURCES.md#host-supplied-catalog).
An optional `SessionOptions::type1_fonts` catalog supplies
[Type 1 font bytes](../Runtime/FONT-RESOURCES.md#host-supplied-type-1-bytes)
to builds with FreeType enabled.
An optional `OutputSink` is borrowed for the lifetime of the session. It
receives recorded pages, in order, before `evaluate` returns, including pages
completed before a later PostScript error. Sink exceptions propagate to the
caller; any remaining pages from that call are discarded. The PostScript
effects already made by that submission, including the production of those
pages, remain. Later calls never replay source or retry earlier pages.

Sessions are independent. Calls on one session must be serialized, and its
sink cannot call back into that session.
