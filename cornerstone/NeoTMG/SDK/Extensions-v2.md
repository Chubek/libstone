# Structured extension protocol (v2)

NeoTMG keeps the established TMG parsing semantics and v1 byte-oriented
extension contract. In addition, the same versioned structured scanner
action protocol is available to native ABI v2 libraries and scripts.

## Scanner action

Register a script from the command line:

    printf x | bin/neotmg translate /path/to/grammar.t --full --render \
        --action-structured step=mull:examples/extensions/action-v2.mull

A grammar can use `main: step eof;`. Substitute `lua`, `ccamr`, or
`xtl` with the corresponding example. Embedders use the same factory:

    use NeoTMG::Extensions ();
    $sdk->register(action => step =>
        NeoTMG::Extensions::script_action($sdk,'mull','step.mull',1));

The script receives `kind = "action-v2"`, the current scanner word as
`data`, and the request model:

    {"version":2,"word":"","remaining":"x","pos":0,"args":[],"state":{}}

* `pos` is the current zero-based byte offset; `remaining` is the input
  suffix starting there. `args` contains the resolved action arguments.
* `state` is a detached JSON-compatible snapshot of the per-run state.
  No mutation is applied merely because a script edited its local model.
* MuLL receives typed records/lists (zero-based lists). Lua and CCAMR
  receive typed tables (one-based arrays, JSON null maps to nil); they
  additionally receive the exact canonical request JSON as `model_json`.
  Xtl receives `model_json` as a variable. Xtl plugins may use their own
  JSON library; this adapter does not implement a Tcl JSON parser.
* Scanner strings and state strings use code points U+0000..U+00FF to
  represent octets; for example `"\u00ff"` represents the single byte FF,
  not its UTF-8 encoding. Use JSON escaping for NUL/control characters.
  An arbitrary Unicode string must first be encoded to UTF-8 bytes.
  Model values use portable finite numbers of magnitude at most 2^53-1,
  booleans, null, strings, arrays and objects. Cycles, Perl objects and
  wider Unicode strings are rejected at the boundary.

Return one JSON object. A successful response may specify any subset of
`consume`, `word`, `text`, `state` and `diagnostics`:

    {"ok":true,"consume":1,"word":"x","text":"X",
     "state":{"seen":true},"diagnostics":["recognized x"]}

`consume` is an integer no greater than the remaining input length.
`word` replaces the current scanner string and `text` delivers one
translation (including an explicitly empty string). `state` replaces
the state object atomically, after every field has been validated.
`diagnostics` is a list of byte strings appended to the diagnostic
channel. Unknown fields, malformed JSON, invalid lengths and types
are errors, not partial matches. Requests and replies are bounded at
16 MiB and JSON nesting is bounded at 128.

Return `{"ok":false}` for ordinary backtracking failure; no state change
or consume is permitted. `{"ok":false,"error":"explanation"}` is a fatal
action error rather than grammar failure. A successful structured action
can return the literal translation `"fail"` without ambiguity. Its
accepted state and emitted diagnostic follow TMG's normal historical
side-effect semantics on subsequent backtracking. The legacy
`--action NAME=LANG:FILE` and v1 native actions still use their original
translation text / exact `fail` sentinel contract.

## Native plugin v2

Build the loader and the example on a POSIX host:

    make native
    cc -std=c99 -fPIC -shared -ISDK examples/extensions/native-v2.c -o build/native-v2.so
    bin/neotmg list --native-plugin build/native-v2.so
    printf ab | bin/neotmg translate /path/to/grammar.t --full --render \
        --native-plugin build/native-v2.so

Use grammar `main: v2match v2match eof = { 2 1 };` for that example.
It consumes each input byte, stores state after the first match, emits
AB, and reports a diagnostic. In a real plugin, parse the JSON request
with a proper JSON parser rather than matching the fixture's exact
canonical snippets.

The v2 symbol `neotmg_plugin_v2` returns the new
`struct neotmg_plugin_v2_descriptor` declared in
[`neotmg_plugin.h`](neotmg_plugin.h). Its base has the v1 layout, with
`abi_version=NEOTMG_ABI_VERSION_V2` and `struct_size=sizeof(descriptor)`.
Optional `initialize` and `finalize` hooks execute once per loaded handle;
failure to initialize rejects the load. Ordinary v1 binaries still load
without rebuilding and retain their original four extension roles.
Compiled parsers and registry callbacks keep a strong handle reference
until they are no longer in use.

| V2 role | Request | Result |
| --- | --- | --- |
| action | data=word, arg=request JSON, kind=action-v2 | response JSON |
| parser | data=grammar, arg=input, kind=run options JSON | raw text |
| pass | data=artifact bytes, arg=argument, kind=artifact kind | raw bytes, invalidates stale model |
| selector | as pass | assembly bytes |
| frontend | data=source, arg=absent, kind=source | JSON model object |
| validator | data=model JSON, arg=absent, kind=model | no bytes on success; error callback on rejection |
| generator | data=model JSON, arg=absent, kind=model | JSON artifact with kind and data, optional plain/marker/model |
| sink | data=artifact bytes, arg=argument, kind=artifact kind | no result bytes |

The eight roles use the same SDK registry as Perl extensions.
Output and diagnostic byte spans are copied; plugins cannot retain host
call pointers. Both allocator hooks or neither must be supplied.
The host bounds total copied input bytes and each copied output or
diagnostic buffer to 64 MiB by default; change this using
`NEOTMG_MAX_NATIVE_BYTES`. ABI descriptors have at most 4096 entries.
This does not constrain a plugin's own allocations or execution time.

## External process transport

All built-in child process adapters share a binary-safe synchronous
transport with a seekable stdin and concurrently drained stdout/stderr.
These limits apply per invocation:

| Environment variable | Default |
| --- | --- |
| NEOTMG_PROCESS_TIMEOUT | 30 seconds; monotonic deadline |
| NEOTMG_MAX_PROCESS_INPUT | 64 MiB |
| NEOTMG_MAX_PROCESS_OUTPUT | 64 MiB each of stdout and stderr |

An exceeded limit terminates and reaps the process, including its ordinary
process-group descendants. The transport does not invoke a shell and
retains separate raw stdout/stderr and the wait status. Child output is
buffered and diagnostics are delivered after completion.
Trusted scripts can still consume resources outside these channels
(e.g. files, memory or escaping the process group). This is not a
sandbox, and in-process Perl/native plugins execute with host permissions.
