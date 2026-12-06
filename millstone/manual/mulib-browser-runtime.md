# Native browser runtime (restricted automation profile)

`mulib-browser-runtime.h` composes the original native DOM, opt-in HTML
parser, MicroJS/MiniVM, the browser event loop, web timers, and browser-fetch.
It is a separate host, not a change to the ABI or semantics of the legacy
`browser-engine` static-tree host. It is an initial integration slice, not a
WHATWG browser or a JavaScript sandbox for hostile sites.

## Build and verification

From the `millstone/` directory, with a C11 compiler:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels \
  tests/test-browser-runtime.c -lm -o /tmp/test-browser-runtime
/tmp/test-browser-runtime
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels \
  examples/modules/browser-runtime.c -lm -o /tmp/browser-runtime
/tmp/browser-runtime
```

The regression source is discovered by the existing focused-test CMake glob
when `MULIB_BUILD_TESTS` is enabled. See the [implementation switch closure](../tests/fixtures/browser_runtime_impl.h).
Use those switches in one implementation TU; other consumers include
`mulib-browser-runtime.h` without switches. No runtime network or credentials
are needed for the test. The tests specify behavior, not an external audit or
full browser conformance result.

## Document and execution contract

- `create(NULL)` selects bounded defaults. A custom configuration must set
  finite nonzero HTML, heap, wrapper, text and queue limits; zero mutation
  budget makes the profile read-only. Timers have 64 slots. The parser
  bounds the initial tree; mutation and text quotas separately bound retained
  DOM allocations. The MicroJS limits additionally apply to each invocation.
- `load_html` stages the new native document, realm and globals and commits
  together. Old handles, timers, and pending microtasks are discarded on
  successful replacement; failure leaves the old page unchanged. A markup
  `script` element is stored as inert literal text in this profile, never
  executed or fetched. The parser still rejects unsupported markup rather
  than claiming HTML5 recovery. It accepts a limited raw-text script syntax,
  not the full script-data tokenizer state machine.
- `load_url` uses a caller-authorized `mulib_browser_fetch_t`, caps response
  bytes before retrieval, requires a successful text/html response and commits
  only after parsing/realm setup. The status output is unchanged on failure.
  The transport must itself enforce DNS/IP/redirect policies, TLS certificate
  verification and I/O deadlines. No redirect, credentials, cookie jar,
  history, cache, asynchronous transport or subresource handling is added.
- `document` returns a borrowed read-only native DOM node for extraction.
  Do not cast away const, mutate/adopt its nodes, or destroy the document.
  It expires on successful navigation or runtime destruction. DOM methods
  below are the supported mutation path.
- `eval` explicitly executes host-selected source; it does not evaluate
  markup, attribute handlers, external scripts or modules. It cannot run
  while a microtask checkpoint is pending. Runtime errors preserve earlier
  effects, including queued jobs. Host code must call `step` after each
  invocation, including failing ones, to continue dispatch.
- `step(now_ms)` uses a caller-supplied nondecreasing clock (initially zero).
  Drain a bounded chunk of already queued microtasks first, otherwise run one
  earliest due timer and then a bounded checkpoint. `checkpoint` is true if
  no microtasks remain, even if future timers exist. `callbacks` includes
  the timer, if any; `errors` and `first_error` report consumed failing jobs.
  A callback may queue more jobs. The host must impose an overall deadline,
  total turn/callback budget and process-level resource constraints; repeated
  bounded turns are not an overall execution limit.

## Script-visible subset

| Name | Supported behavior |
| --- | --- |
| `document.querySelector(s)` | First descendant matching a single ASCII type, `#id`, `.class` or `*`; null on miss; error on unsupported selector. |
| `document.getElementById(s)` | Exact native UTF-16 ID match or null. |
| `element.querySelector(s)` | Same selector profile, scoped to descendants. |
| `element.getAttribute(name)` | No-namespace attribute value or null. Exact name, no coercion. |
| `element.getTextContent()` | Bounded live native text, preserving UTF-16 code units through the WTF-8 boundary. |
| `element.setTextContent(s)` | Explicit bounded native mutation preserving embedded NUL and lone surrogates. |
| `queueMicrotask(fn)` | Rooted function posted to the browser FIFO, no arguments. |
| `setTimeout(fn, delay)` | One-shot timer, integer nonnegative milliseconds, optional delay defaults to zero. No string eval or extra args. |
| `clearTimeout(id)` | Cancel known timer; unknown IDs are no-ops. |

The text methods are deliberately named as methods: MicroJS does not yet have
native property accessor descriptors, so pretending `textContent` is a live
writable property would be misleading. Native object wrappers have stable
identity for the page lifetime, are GC-rooted in a bounded cache and use
private C callback contexts rather than script-supplied pointers or numeric
node IDs. Methods are bound to the wrapped node, not generic WebIDL methods;
ordinary JS properties remain mutable. There is no prototype/brand conformance,
`window`, event listener binding, Promise, Fetch API, layout, or worker support.
The runtime does not expose a raw MicroJS state or a second job queue.

Results follow MicroJS ownership rules; release each result with
`mulib_microjs_value_free`. Destroying the runtime releases native wrapper
roots and pending callbacks before destroying the realm/document. Callers may
release an outstanding result after destruction, but cannot execute its realm.
The host is externally serialized, not thread safe. Load, eval, step and
teardown reject or ignore reentrant calls during host callbacks.

## Next integration boundaries

1. Add native property descriptors, receiver/brand checks and a WebIDL binding
   generator using the original `webidl` corpus; then migrate methods to the
   standards-shaped DOM API. Keep wrapper lifetime coupled to the native realm.
2. Add parser-blocking classic scripts, module linking, async/defer and one
   authoritative task/microtask queue. Advance the MicroJS conformance ledger
   and Test262 coverage before attempting framework support.
3. Connect asynchronous Fetch, CORS, cookies, navigation/history and storage
   to the same origin and context model. Add DOM event dispatch and mutation
   observers without reentering a running VM.
4. Provide a host-side Prowse backend and OpenAI/MCP tools over validated
   snapshots and explicit actions. The API key belongs in the trusted host,
   never in page globals or content. Page text is untrusted data, not agent
   instructions; validate tool arguments and require authorization for effects.
5. Run isolated hostile-input and fault-injection tests; use a process broker
   and real sandbox before executing untrusted JavaScript. No security
   certification or Web Platform Tests coverage is implied by this slice.
