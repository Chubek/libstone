# Browser kernel additions — registered staging inventory

The 224 staging kernels listed below are registered in `MANIFEST.yaml` as
bounded, engineering-profile `static-inline` modules. They remain **partial /
not release-ready**: this set implements bounded C11 mechanisms for all 224 new
kernel names proposed in the preceding browser architecture audit. It is not a
functional complete browser, a complete ECMAScript engine, or a
standards-conformance claim. No existing MuLIB header is replaced. Existing
APIs must be reconciled before these kernels are treated as integrated.

This manual replaces the removed `MANIFEST.md.additions` review ledger. It is a
review inventory, not a drop-in manifest: the canonical module entries live in
`MANIFEST.yaml`. The entries share this page; dedicated
`manual/mulib-<name>.md` files and standard-path standalone examples remain
outstanding work. Compile and smoke verification is described in
[`kernels/detail/mulib-browser-additions-check.sh`](../kernels/detail/mulib-browser-additions-check.sh).

## Inventory and integration contract

- 224 public `kernels/mulib-*.h` files, one shared detail header, two generated data tables, and a standalone behavioral smoke source plus compile-check script.
- The 224 names were compared with the GitHub `master` kernel tree identified by SHA `2c452b03721d35e0381474fb8b960dde38220e3b`; no filename collisions were found in that snapshot. Upstream C source was not checked out in the build environment (GitHub DNS was unavailable); integration against the complete existing tree was not tested.
- Headers are C11 static-inline staging implementations with namespaced functions; they do not emit archive symbols or use `MULIB_IMPL_*` switches. `<math.h>` helpers may require `-lm`. `microjs-atomics` requires C11 atomics. C++ source compatibility is unverified. The final implementation should adopt each upstream family's appropriate linkage contract and eliminate redundant helpers.
- Common internal types: `muba_span` is borrowed length-delimited bytes, not necessarily a C string; `muba_buf` is owned resizable bytes, zero-init before use, free with `muba_free`. Length is in bytes unless the API explicitly takes `uint16_t` code units or another unit. Do not shallow-copy owning structs. Non-owning tables and callback contexts must remain valid; zero-initialize state and supply actual allocated capacities. Most functions return 1 for success, 0 for invalid/unsupported/failure; specialized enum, comparison, count, status and pointer returns are described by their signatures and code. `muba_append` requires nonaliasing input; output staging helpers are not universal rollback mechanisms. Callback side effects cannot be undone. No shared mutable instance is thread-safe unless explicitly using atomics.
- `detail/mulib-html-named-data.inc`: 2,231 named-reference spellings generated from Python 3.13 `html.entities.html5` (HTML standard data). Regenerate from the authoritative WHATWG entity dataset and pin provenance before merge.
- `detail/mulib-unicode-ident-data.inc`: 684 ID_Start ranges and 799 ID_Continue ranges derived at generation time from Python `regex` 2026.5.9 Unicode property lookup. No Python runtime dependency. Pin the exact Unicode release and regenerate from the official UCD before claiming conformance.
- Many provider kernels only perform validation, bounded state transitions, or invoke a caller-supplied callback; no actual device, network, OS sandbox, cryptographic trust boundary, storage transaction or JavaScript execution is implied. Security predicates accept host-supplied metadata and must not be used as sole authorization boundaries.
- Use only for controlled development input until ownership, limits, allocator injection, reentrancy, fuzzing and security integration have been reviewed. The common buffer currently uses `malloc/realloc/free`; it is not connected to Mulib's allocator or browser resource accounting. External callback output bounds must be enforced during production, not just afterward.

## Verification performed in isolated staging tree

| Check | Result |
|---|---|
| Every public header independently, GCC C11 `-Wall -Wextra -Wpedantic -Werror -fsyntax-only` | 224/224 passed |
| One translation unit including all 224 public headers, GCC and Clang C11 strict warnings, linked with `-lm` | Passed on both |
| `detail/mulib-browser-additions-smoke.c` with GCC | 9 behavioral groups passed |
| Same smoke test with Clang AddressSanitizer + UndefinedBehaviorSanitizer and leak detection | 9 behavioral groups passed |
| Full upstream build, upstream ABI collision audit, Test262, WPT, html5lib, Wasm spec, PSL/IDNA official tests | Not run |

Reproduce the standalone checks from this package root:

```sh
sh kernels/detail/mulib-browser-additions-check.sh
```

This test is representative, not 224 independent behavioral test suites. Compiler success does not prove memory safety or standard semantics.

## Priority legend

P0 = JS/DOM/HTML/bindings/Fetch/isolation and renderer transport foundations. P1 = standards breadth, CSS/layout, storage, workers and Wasm. P2 = optional hardware/device/media providers. Priorities are suggested implementation order, not maturity or risk ratings. Security review remains mandatory for all exposed features.

## JS runtime (17) — P0

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-microjs-object.h` | Bounded own data descriptors and prototype-chain lookup; nonwritable/nonconfigurable enforcement. | Accessors, symbols, proxy/exotic semantics, GC and MicroJS adapter. | — |
| `mulib-microjs-symbol.h` | Monotonic symbol identifiers and bounded registry with borrowed keys. | Well-known symbols, GC, per-agent registry and VM values. | — |
| `mulib-microjs-bigint.h` | BigInt literal parsing and checked arithmetic on bounded bigint. | Full BigInt operators, arbitrary precision, coercion and VM adapter. | `bigint` |
| `mulib-microjs-coercion.h` | Primitive truthiness, strict numeric equality and ToInt32 modulo. | Object coercion, string-to-number, abstract equality and engine value adapter. | — |
| `mulib-microjs-realm.h` | Bounded realm registry with global and intrinsic handles. | Intrinsics installation, execution contexts, isolation and actual MicroJS binding. | — |
| `mulib-microjs-exception.h` | Completion records and finally override rule. | Exception objects, stack unwinding and abrupt completion integration. | — |
| `mulib-microjs-proxy.h` | Get-trap invariant for nonconfigurable nonwritable data properties. | All internal methods, accessor invariants, revocation and Reflect. | `microjs-object` |
| `mulib-microjs-iterator.h` | Bounded next/close state and callback iterator. | JS IteratorResult objects, async iterator and abrupt completion rules. | — |
| `mulib-microjs-generator.h` | Generator lifecycle transitions with resumable host callback. | Suspended interpreter stacks, yield delegation, throw/return. | — |
| `mulib-microjs-async.h` | One-shot deferred continuation posted to a caller-provided queue. | Promise integration, rejection propagation and suspended VM frames. | — |
| `mulib-microjs-agent.h` | Agent identity and cluster equality. | Threaded agents, scheduling, memory model and VM execution. | — |
| `mulib-microjs-weakref.h` | Weak handle clearing against host liveness predicate. | GC ephemerons, WeakMap/Set, finalization jobs and rooting. | — |
| `mulib-microjs-regexp.h` | Literal UTF-16 substring matching with sticky mode and ASCII case folding. | Full RegExp grammar, backtracking, Unicode properties, flags and capture groups. | — |
| `mulib-microjs-buffer.h` | Owned zeroed ArrayBuffer-like bytes, detach, little-endian uint32 access. | Typed-array exotic objects, shared memory, resizable buffers and VM adapter. | — |
| `mulib-microjs-atomics.h` | C11 sequentially consistent int32 load/store/add/compare exchange. | Wait/notify, shared buffers, JS conversion and agent memory rules. | — |
| `mulib-microjs-intrinsics.h` | Bounded intrinsic registry with duplicate detection. | Actual ECMA constructors/prototypes, descriptors and realm bootstrap. | — |
| `mulib-microjs-debug.h` | Bounded stack trace push/pop and top-frame access. | Engine instrumentation, debugger breakpoints, source maps and pause protocol. | — |

## General (12) — P0/P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-bigint.h` | Signed bounded 256-bit integer add/subtract, multiply, decimal parse and format. | Unbounded limbs, general division, shifts, bitwise operations and runtime integration. | — |
| `mulib-floatparse.h` | Bounded decimal syntax validation and C strtod conversion. | Locale-independent correct rounding and ECMAScript grammar. | — |
| `mulib-floatformat.h` | Round-trip candidate search using snprintf/strtod in current C locale. | Correct shortest decimal and ECMAScript formatting; locale independence. | — |
| `mulib-utf16.h` | UTF-8/WTF-8 decoding to native-endian UTF-16 and UTF-16 encoding. | Streaming, endian-specific formats and exhaustive encoding conformance. | — |
| `mulib-wtf8.h` | Lossless UTF-16/WTF-8 conversions. | Canonical WTF-8 validation and integration. | `utf16` |
| `mulib-unicode-ident.h` | Generated ID_Start and ID_Continue Unicode property range lookup, with ECMAScript dollar, underscore and join controls. | Pin the Unicode data version to ECMA-262 requirements, regenerate from official files and integrate escape-aware lexing. | — |
| `mulib-timezone.h` | Fixed offset conversion and validated transition lookup. | IANA tzdb, DST ambiguity and historical calendar rules. | — |
| `mulib-locale-collation.h` | ASCII case-insensitive lexicographic comparison. | Unicode Collation Algorithm, CLDR tailoring and normalization. | — |
| `mulib-locale-number.h` | Decimal integer grouping with caller-supplied separator. | CLDR formatting, rounding, numbering systems and units. | — |
| `mulib-locale-datetime.h` | Validated Gregorian ISO calendar date formatting. | Locale calendars, timezones, patterns and CLDR. | — |
| `mulib-locale-plural.h` | English and French integer cardinal one/other selection. | CLDR operands, fractions, ordinals and other locales. | — |
| `mulib-locale-segment.h` | UTF-8 code point boundary iteration. | Grapheme, word and sentence segmentation using Unicode/CLDR. | — |

## HTML (13) — P0

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-html-entities.h` | HTML5 named reference table (including legacy spellings), longest matching, attribute ambiguity checks and numeric scalar/remapping rules. | Tokenizer integration, streaming, parse error reporting and differential conformance. | — |
| `mulib-html-encoding.h` | BOM detection, explicit transport-label fallback, Windows-1252 default. | HTML meta prescan and Encoding Standard label resolution. | — |
| `mulib-html-parser.h` | Incremental ASCII tag/text tokenizer with quoted attribute awareness, callback pause and byte budget. | WHATWG tokenizer states, raw text, comments, tree building, native DOM and parser-inserted scripts. | — |
| `mulib-html-fragment.h` | Fragment tokenization through incremental parser with byte limit. | Context-dependent insertion modes and native fragment construction. | `html-parser` |
| `mulib-html-elements.h` | Classification of HTML void elements. | Interface registry, namespace and specialized element behavior. | — |
| `mulib-html-attributes.h` | Boolean reflection and bounded enumerated attribute lookup. | Full reflection, invalid/missing defaults and URL attributes. | — |
| `mulib-html-script.h` | Script scheduling class for classic and module scripts. | Preparation, MIME validation, blocking stylesheet interactions and actual execution. | — |
| `mulib-html-form.h` | Required text and bounded numeric range validation helpers. | Form ownership, submission, successful controls, validation events. | — |
| `mulib-html-template.h` | Template fragment handle lifecycle; explicit ownership transfer. | Inert owner documents, cloning and declarative shadow roots. | — |
| `mulib-html-custom-element.h` | ASCII custom-element name validation including reserved names. | Full name grammar, registry, reactions, construction stack and upgrade. | — |
| `mulib-html-iframe.h` | Frame metadata and child attachment validation. | Navigation, sandbox, WindowProxy and nested contexts integration. | — |
| `mulib-html-editing.h` | Transactional UTF-16 text splice on caller buffer. | Selection, editing host, composition, undo and DOM input events. | — |
| `mulib-html-serialize.h` | Escape text and quoted attribute values into owned output. | Full HTML serialization, namespace, raw text and void handling. | — |

## DOM (11) — P0

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-dom-observer.h` | Bounded mutation record queue with synchronous batch drain. | MutationObserver registration, filtering, microtask delivery and DOM integration. | — |
| `mulib-dom-shadow.h` | Host/root attachment record with open/closed mode. | Tree integration, root lifetime, event retargeting and shadow DOM rules. | — |
| `mulib-dom-slot.h` | First matching named-slot lookup over borrowed name records. | Automatic/manual assignment, slotchange and flattened tree. | — |
| `mulib-dom-eventpath.h` | Build bounded ancestor path via host parent callback, reject cycles. | Shadow retargeting, composed paths and relatedTarget semantics. | — |
| `mulib-dom-tokenlist.h` | ASCII whitespace token containment and validation. | Live reflected token list, mutation and exceptions. | — |
| `mulib-dom-collection.h` | Live indexed access through count/item callbacks. | Named properties, iteration, query filters and version invalidation. | — |
| `mulib-dom-traversal.h` | Bounded preorder successor via first-child/next-sibling/parent callbacks. | NodeIterator, TreeWalker filtering and mutation adjustment. | — |
| `mulib-dom-selection.h` | Selection anchor/focus offsets and collapsed predicate. | Live Range adjustment, direction, tree validation and events. | — |
| `mulib-dom-implementation.h` | Document factory dispatch by document kind. | Actual document creation, DOMParser, XML/HTML integration. | — |
| `mulib-dom-handle.h` | Generation-checked bounded native handles with release. | Tracing, weak handles, concurrency and ownership integration. | — |
| `mulib-dom-lifetime.h` | Explicit retain/release with checked reference count and finalizer callback. | Cycle tracing across JS and DOM, document ownership and GC integration. | — |

## WebIDL (10) — P0

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-webidl-convert.h` | Modulo signed/unsigned integer conversion, clamp ties-to-even and boolean. | ECMAScript ToPrimitive/ToNumber, strings, dictionaries and overload integration. | — |
| `mulib-webidl-overload.h` | Arity-based unique candidate selection. | Distinguishing argument types, variadics, overload conversion and errors. | — |
| `mulib-webidl-dictionary.h` | Required field presence validation and default substitution. | Dictionary inheritance, JS getters, conversion order and exceptions. | — |
| `mulib-webidl-union.h` | Unique type-mask branch selection. | WebIDL type precedence, nullable/dictionary conversions and JS runtime. | — |
| `mulib-webidl-callback.h` | Host callback invocation with non-reentrant guard. | JS callable validation, realm entry, exceptions and callback lifetime. | — |
| `mulib-webidl-platformobject.h` | Native object brand check with bounded interface inheritance chain. | JS internal methods, property descriptors, exotic indexed/named objects. | — |
| `mulib-webidl-exposure.h` | Realm-mask, secure context and feature gate predicate. | Extended attributes, per-interface/member exposure and install integration. | — |
| `mulib-webidl-exception.h` | DOMException name lookup for selected legacy codes. | Complete DOMException values, JS errors and realm prototypes. | — |
| `mulib-webidl-wrappercache.h` | Bounded per-realm native-to-wrapper cache with explicit removal. | Weak rooting, GC cleanup and object lifetime. | — |
| `mulib-webidl-install.h` | Ordered interface installation through host callback; stop on first failure. | Transactional realm bootstrap, prototype construction and generated bindings. | — |

## Network (10) — P0/P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-whatwg-url.h` | Strict ASCII HTTP(S) URL decomposition into borrowed scheme/authority/path/query/fragment. | WHATWG state machine, relative resolution, IDNA, special schemes and URL serialization. | — |
| `mulib-urlsearchparams.h` | Form URL encoding and percent/plus decoding of individual components. | Ordered duplicate tuple list, parsing, sort, UTF-8 replacement. | — |
| `mulib-punycode.h` | RFC 3492 encoding of bounded Unicode scalar labels. | Decoder, full IDNA validation, normalization and conformance tests. | — |
| `mulib-idna.h` | Strict ASCII DNS label validation and lowercase normalization. | UTS #46 mapping, Punycode integration, Bidi and contextual rules. | — |
| `mulib-publicsuffix.h` | Longest exact/wildcard/exception suffix match against caller-supplied rule list. | PSL data ingestion, IDNA, private section policy and canonical validation. | — |
| `mulib-mime-sniff.h` | Signature detection for PNG, GIF, JPEG, PDF and WebP. | WHATWG sniffing contexts, text/binary detection and supplied type policy. | — |
| `mulib-web-encoding.h` | UTF-8 validation/replacement and Windows-1252 decoding. | Streaming state, UTF-16, other legacy encoding tables and exact error consumption. | — |
| `mulib-brotli.h` | Bounded Brotli window-bit header decoder. | Meta-block decoder, Huffman, dictionary, transforms and decompression. | — |
| `mulib-hpack.h` | HPACK prefix integer codec with overflow/truncation checks. | Static/dynamic tables, Huffman and header block processing. | — |
| `mulib-http2-session.h` | Checked flow control window accounting and stream ID allocation. | Complete connection/stream state, SETTINGS, HPACK, TLS transport. | — |

## Fetch (10) — P0

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-fetch-request.h` | HTTP method token validation and forbidden method check. | Request construction, modes, credentials, cloning and bodies. | — |
| `mulib-fetch-response.h` | Status validation and null-body status classification. | Response filtering, opaque redirects and body lifetime. | — |
| `mulib-fetch-headers.h` | Validate HTTP header names and values, normalized case-insensitive lookup. | Header list combination, guards, forbidden headers and structured parsing. | — |
| `mulib-fetch-body.h` | Owned byte body with one-shot consume and explicit release. | Streaming, tee, body mixin and promise integration. | — |
| `mulib-fetch-cors.h` | Access-Control-Allow-Origin and credentials check with exact serialized origins. | Preflight, exposed headers, safelist, opaque origins and Fetch integration. | — |
| `mulib-fetch-credentials.h` | Credentials inclusion predicate for omit/same-origin/include. | Cookie, TLS client certificate and authentication integration. | — |
| `mulib-fetch-redirect.h` | Redirect status detection and method rewrite predicate. | URL resolution, origin changes, body replay, redirect limits and referrer updates. | — |
| `mulib-fetch-referrer.h` | Decision for no-referrer, origin, strict-origin and strict-origin-when-cross-origin. | Full policy parser, URL stripping and document integration. | — |
| `mulib-fetch-integrity.h` | Constant-time digest equality for host-computed digest. | SRI parsing, hash selection, CORS eligibility and cryptographic provider. | — |
| `mulib-fetch-preflight-cache.h` | Expiry and exact origin/URL/method/credential key lookup. | Partition keys, header names, wildcard, max age and eviction. | — |

## Security (12) — P0

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-web-csp.h` | Tokenized directive lookup, first duplicate wins. No authorization decision. | Full source expressions, nonce/hash semantics, enforcement and reporting. | — |
| `mulib-web-coop.h` | Exact recognized policy token to numeric ID; unknown returns -1. | Browsing context group switching and opener isolation. | — |
| `mulib-web-coep.h` | Exact recognized policy token to numeric ID; unknown returns -1. | Fetch integration and isolation enforcement. | — |
| `mulib-web-corp.h` | Exact recognized policy token to numeric ID; unknown returns -1. | Actual request mode and response policy enforcement. | — |
| `mulib-web-mixedcontent.h` | Recognize three host policy labels; not a standard HTTP header parser. | Actual mixed-content categorization and upgrade policy. | — |
| `mulib-web-hsts.h` | Checked max-age expiry calculation with saturation. | Header parsing, includeSubDomains, preload and transport integration. | — |
| `mulib-web-securecontext.h` | Conservative HTTPS plus secure ancestor predicate. | Potentially trustworthy origins, localhost, file and inherited contexts. | — |
| `mulib-web-permissions-policy.h` | Explicit feature mask intersection and permission check. | Policy parsing, origin allowlists, inherited policies and enforcement. | — |
| `mulib-web-trustedtypes.h` | Brand and policy identity check for host-created trusted values. | Unforgeable JS platform objects, policy registry and CSP sink enforcement. | — |
| `mulib-web-storagekey.h` | Exact equality of serialized origin, top-level site and nonce. | Opaque origin semantics, partitioning and serialization. | — |
| `mulib-web-site.h` | Schemeful-site equality on precomputed registrable domains. | PSL and URL integration, opaque origins and IP handling. | — |
| `mulib-web-sandboxflags.h` | Conservative union of inherited restriction masks. | HTML sandbox token parsing, navigation and enforcement. | — |

## Web core (22) — P0/P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-web-readablestream.h` | Bounded owned byte FIFO with close/error and pull semantics. | JS stream objects, BYOB, locks, tee and promise backpressure. | — |
| `mulib-web-writablestream.h` | Synchronous bounded sink writes with close/failure state. | Async sink algorithms, locks, backpressure and promises. | — |
| `mulib-web-transformstream.h` | Synchronous byte transform callback with bounded output. | Asynchronous transform controller, queueing and JS stream integration. | — |
| `mulib-web-streamqueue.h` | High-water-mark desired size and checked queue accounting. | Chunk size algorithms, promises, pull scheduling and cancellation. | — |
| `mulib-web-abort.h` | One-shot abort with reason and bounded listener callbacks. | AbortSignal.any/timeout, event targets, removal and JS exceptions. | — |
| `mulib-web-blob.h` | Owned byte blob, slice with signed indices and explicit free. | Type normalization, JS Blob constructors, streaming and file backing. | — |
| `mulib-web-file.h` | Owned file name, last-modified metadata and blob bytes. | FileList, native file providers and JS wrappers. | `web-blob` |
| `mulib-web-filereader.h` | Synchronous blob-to-owned-buffer read. | Asynchronous FileReader state, events, data URLs and abort. | `web-blob` |
| `mulib-web-formdata.h` | Ordered borrowed name/value entries and duplicate-aware append. | Blob/file entries, multipart generation, set/delete and JS iteration. | — |
| `mulib-web-structuredclone.h` | Owned byte copy and transfer of ArrayBuffer backing store. | Graph traversal, cycles, transfer list validation, JS object types and realm creation. | `microjs-buffer` |
| `mulib-web-messageport.h` | Bounded queued host message handles and close state. | Entanglement transfer, structured clone, event loop and worker delivery. | — |
| `mulib-web-broadcast.h` | Channel and storage key match predicate for routing. | Registration, serialization, asynchronous delivery and partition policy. | `web-storagekey` |
| `mulib-web-textcodec.h` | UTF-16 to UTF-8 USVString encoding and bounded streaming UTF-8 decoding with replacement, fatal and BOM options. | Streaming decoder, fatal and ignoreBOM modes, all labels. | `utf16`, `web-encoding` |
| `mulib-web-compressionstream.h` | Algorithm name selection for provider-backed compression. | Actual streaming compression/decompression, validation and backpressure. | — |
| `mulib-web-bloburl.h` | Origin-scoped opaque object registry lookup/revocation. | URL generation, entropy, origin checks and lifetime. | — |
| `mulib-web-console.h` | Severity-tagged message forwarding to host. | Console formatting, counters, groups and timers. | — |
| `mulib-web-performance.h` | Caller-clocked monotonic-relative time and duration validation. | Performance entries, observer delivery and timing privacy. | — |
| `mulib-web-reporting.h` | Bounded report queue with origin/type and timestamp. | Reporting endpoints, delivery, privacy and retries. | — |
| `mulib-web-eventsource.h` | SSE line field split and CR trimming. | Event accumulation, reconnect, Last-Event-ID and Fetch integration. | — |
| `mulib-web-xhr.h` | Ready-state transition checking. | Network operations, response types, abort, timeout, events and CORS. | — |
| `mulib-web-beacon.h` | Bounded keepalive payload reservation and release. | Fetch scheduling, origin policy and asynchronous send. | — |
| `mulib-web-crypto.h` | Explicit entropy provider dispatch with Web Crypto getRandomValues byte limit. | Secure provider, SubtleCrypto, keys, algorithms and JS typed arrays. | — |

## Storage (10) — P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-indexeddb-key.h` | Non-NaN numeric and byte string keys with deterministic ordering. | Date/binary/array types, UTF-16 ordering, key path extraction and serialization. | — |
| `mulib-indexeddb-store.h` | Bounded ordered borrowed records and atomic in-memory batches. | Persistence, structured clone, key generators, transaction isolation. | `indexeddb-key` |
| `mulib-indexeddb-index.h` | Secondary index uniqueness validation against caller-supplied key list. | MultiEntry, primary-key ordering, index maintenance and transactions. | `indexeddb-key` |
| `mulib-indexeddb-transaction.h` | Explicit transaction state and commit/rollback callback dispatch. | ACID storage, scope locking, scheduling and event loop rules. | — |
| `mulib-indexeddb-cursor.h` | Forward/reverse cursor over an immutable ordered store snapshot. | Live transaction cursor, key ranges, continue and update/delete. | `indexeddb-store` |
| `mulib-indexeddb-request.h` | One-shot pending/result/error settlement. | Asynchronous events, request reuse, transaction association and JS bindings. | — |
| `mulib-web-cachestorage.h` | Bounded exact URL entries; lookup matches only GET. | Insertion, Vary, ignore options, storage partitioning, response cloning and persistence. | — |
| `mulib-web-storagequota.h` | Checked reservation, release and replacement accounting. | Persistent origin quotas, eviction and storage manager. | — |
| `mulib-web-opfs.h` | Lexical component and bounded slash-delimited relative path checks. | Origin-scoped filesystem, handles, sync access and symlink-safe broker. | — |
| `mulib-web-storageevent.h` | Suppress same-document or different-storage-key event targets. | Cross-document storage event scheduling and value snapshots. | `web-storagekey` |

## Workers (9) — P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-web-worker.h` | Synchronous host lifecycle with retry and cancellation. | Thread/agent creation, script fetching, messaging, errors and termination. | — |
| `mulib-web-sharedworker.h` | Match shared worker identity by origin key, URL and name. | Connection ports, lifecycle, policy and process integration. | `web-storagekey` |
| `mulib-web-serviceworker.h` | Longest scope prefix of a fragment-free serialized URL. | Install/activate/update lifecycle, Fetch interception, scope authorization. | — |
| `mulib-web-workerclient.h` | Bounded client lookup and origin filtering. | Client APIs, navigation, focus and message delivery. | — |
| `mulib-web-workerglobal.h` | Worker global environment metadata and exposure check. | Real JS globals, event target, timer/fetch and importScripts. | — |
| `mulib-web-worklet.h` | Bounded dispatch by unique registered processor name. | Worklet modules, isolated realms, audio/paint scheduling and deadlines. | — |
| `mulib-web-locks.h` | Bounded exclusive/shared lock compatibility check. | Wait queues, lock manager, abort and JS callback completion. | — |
| `mulib-web-taskqueue.h` | Round-robin bounded task-source scheduler. | HTML runnable task criteria, microtask checkpoints, priorities and thread safety. | — |
| `mulib-web-agentcluster.h` | Shared-memory eligibility predicate using cluster IDs and isolation state. | Agent construction, cross-origin isolation and memory model integration. | — |

## Wasm (10) — P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-wasm-decode.h` | Wasm v1 preamble and checked unsigned LEB128 section envelope. | Instruction grammar, signed LEB128, all section contents and proposals. | — |
| `mulib-wasm-validate.h` | Wasm v1 MVP section envelope order and uniqueness check. | Full type/instruction validation, section content and post-MVP order. | `wasm-decode` |
| `mulib-wasm-types.h` | MVP numeric value-type decoding and size lookup. | Reference, function, GC, SIMD and recursive types. | — |
| `mulib-wasm-module.h` | Borrowed binary section directory with MVP envelope validation. | Parsed module representation, type checking and ownership. | `wasm-decode`, `wasm-validate` |
| `mulib-wasm-instance.h` | Instance record with explicit host allocation and module identity. | Actual module instantiation, globals, data segments and start function. | `wasm-module` |
| `mulib-wasm-memory.h` | Owned linear memory with 64KiB pages, bounded grow and checked load/store. | Shared memory, memory64, traps and engine integration. | — |
| `mulib-wasm-table.h` | Caller-owned reference table get/set with bounds. | Growth, type checking, function references and GC. | — |
| `mulib-wasm-exec.h` | MVP i32 arithmetic helpers with divide-by-zero and overflow traps. | Instruction interpreter, control stack, calls, memory and validation. | — |
| `mulib-wasm-link.h` | Exact module/name/kind import resolution over supplied exports. | Type compatibility, instantiation, import cycles and resource lifetime. | — |
| `mulib-wasm-jsbridge.h` | Number to i32 bit-pattern conversion and i32 return conversion. | BigInt i64, externref, JS objects, promises and module instantiation. | `webidl-convert` |

## CSS (25) — P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-css-values.h` | Parse a bounded CSS number and optional ASCII unit suffix. | CSS tokenization, functions, escapes, percentages and full property grammar. | `floatparse` |
| `mulib-css-units.h` | Convert px, in, cm, mm, pt, pc, em, rem, vw, vh and percent to px. | Font-relative units, viewport variants, container units and dimensional analysis. | — |
| `mulib-css-functions.h` | Numeric min/max/clamp and checked same-unit arithmetic. | CSS math expression parsing, type algebra and deferred resolution. | — |
| `mulib-css-customprops.h` | Lookup of borrowed custom property values by exact case-sensitive name. | Cascade, recursive var substitution, cycles, fallback and registered properties. | — |
| `mulib-css-shorthand.h` | Expand one to four CSS box-side values in top/right/bottom/left order. | Token grouping, CSS-wide keywords and property-specific expansion. | — |
| `mulib-css-properties.h` | Property metadata lookup for a small common property set. | Generated full property registry, grammar, inherited and initial values. | — |
| `mulib-css-mediaquery.h` | Evaluate individual width/height min/max/exact predicates. | Media query grammar, boolean composition, features and viewport updates. | — |
| `mulib-css-containerquery.h` | Select nearest eligible size container through ancestor records. | Container names, style queries, containment and invalidation. | — |
| `mulib-css-supports.h` | Feature query dispatch through explicit declaration parser callback. | Supports condition grammar, selector queries and declaration parsing. | — |
| `mulib-cssom.h` | Bounded ordered stylesheet rule handle insertion/removal. | CSSRule hierarchy, parsing, origin-clean checks, adoption and live objects. | — |
| `mulib-cssom-style.h` | Bounded borrowed declaration list with replace/remove and priority bit. | CSS parsing, shorthand semantics, serialization and live CSSOM binding. | — |
| `mulib-cssom-typed.h` | Typed numeric value with explicit unit and compatible addition. | Full CSS Typed OM class hierarchy and math expressions. | — |
| `mulib-css-invalidation.h` | Deduplicated node dirty-bit queue with bounded capacity. | Selector dependency tracking, subtree invalidation and incremental restyle. | — |
| `mulib-css-pseudoelement.h` | Recognize common pseudo-element identifiers. | Generated content, style inheritance, tree and layout integration. | — |
| `mulib-css-fontface.h` | Font-face weight-range and family matching. | Font loading, source descriptors, fallback and shaping integration. | — |
| `mulib-css-inline.h` | Greedy line wrapping of caller-measured items. | Inline formatting, bidi, baseline, whitespace and Unicode line breaking. | — |
| `mulib-css-block.h` | Adjacent two-margin collapse and checked block vertical extent. | Formatting contexts, clearance, floats and full margin collapse. | — |
| `mulib-css-position.h` | Absolute horizontal/vertical position from start or end inset. | Containing blocks, relative/sticky positioning and sizing constraints. | — |
| `mulib-css-overflow.h` | Scroll range and clamped scroll position for one axis. | Overflow propagation, writing modes, scroll events and smooth scroll. | — |
| `mulib-css-intrinsic.h` | Fit-content size from min-content, max-content and available size. | Actual intrinsic measurement, replaced elements and percentage rules. | — |
| `mulib-css-transform.h` | 2D affine composition and point transformation. | 3D matrices, transform lists, transform origin and interpolation. | — |
| `mulib-css-stacking.h` | Stable z-index ordering within one caller-defined stacking context. | Stacking context creation, paint phases and top layer. | — |
| `mulib-css-animation.h` | Linear normalized time progress with iteration count. | Timing functions, keyframes, fill/direction, compositing and timeline. | — |
| `mulib-css-transition.h` | Linear interpolation of finite numeric endpoints. | Property interpolation, timing functions, reversal and transition events. | — |
| `mulib-css-hittest.h` | Reverse paint-order axis-aligned rectangle hit test. | Clipping, transforms, pointer-events, shadow retargeting and scrolling. | — |

## Providers (17) — P2

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-web-canvas2d.h` | Checked RGBA8 rectangular fill and pixel read on caller-owned canvas. | Paths, transforms, compositing, fonts, origin-clean enforcement and JS API. | — |
| `mulib-web-offscreen-canvas.h` | Explicit offscreen canvas ownership token transfer. | Rendering contexts, transfer-to-image-bitmap and worker bindings. | — |
| `mulib-web-webgl.h` | Validate buffer upload span and dispatch to explicit graphics provider. | WebGL context, complete GLES semantics, shader validation and security. | — |
| `mulib-web-webgpu.h` | Validate buffer range and alignment and forward host buffer write. | GPU device, queue, shader validation, resource limits and error scopes. | — |
| `mulib-web-imagebitmap.h` | Checked RGBA8 image size and bounded pixel copy. | Image decoding, color conversion, alpha and origin taint. | — |
| `mulib-web-audio.h` | In-place finite PCM gain with optional clipping. | Audio graph, sample scheduling, automation, worklets and device output. | — |
| `mulib-web-mediacap.h` | Explicit host media capability query. | Codec configuration parsing, hardware and smoothness/power metrics. | — |
| `mulib-web-mediastream.h` | Bounded track collection with unique IDs and enabled state. | Capture, tracks, constraints, permissions and device lifecycle. | — |
| `mulib-web-mediaelement.h` | Caller-clocked playback position advance and end detection. | Network, decoding, buffering, seek, events and autoplay policy. | — |
| `mulib-web-mediacodec.h` | Bounded encoded chunk submission to explicit decoder provider. | WebCodecs queues, codec negotiation, frame lifetime and asynchronous callbacks. | — |
| `mulib-web-webrtc.h` | Offer/answer signaling transition validation (no networking). | ICE, STUN/TURN, DTLS/SRTP, SDP, negotiation and data channels. | — |
| `mulib-web-geolocation.h` | Validate provider-supplied latitude/longitude/accuracy and permission gate. | Asynchronous watches, timeout, privacy and permission broker. | — |
| `mulib-web-clipboard.h` | Permission-gated text write provider dispatch. | Read, MIME formats, user activation and secure context enforcement. | — |
| `mulib-web-notification.h` | Permission-gated notification provider dispatch. | Permission prompts, lifecycle, actions and service worker events. | — |
| `mulib-web-device.h` | Capability-scoped provider invocation for device handle and byte request. | HID/USB/Bluetooth/serial protocols, chooser, security and permissions. | — |
| `mulib-web-input.h` | Validate finite pointer coordinates, button and event kind. | Keyboard, touch, pointer capture, event dispatch and default actions. | — |
| `mulib-web-accessibility.h` | Basic accessible-name priority from supplied aria-label, label and text. | Accessible name computation, roles, tree, relations and platform APIs. | — |

## Browser orchestration (21) — P0/P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-browser-context.h` | Bounded context registry with parent validation and child-free removal. | Nested context lifecycle, browsing context groups and WindowProxy integration. | — |
| `mulib-browser-window.h` | Stable WindowProxy identity with swappable current realm/window. | Cross-origin proxy semantics, closed state and navigation lifecycle. | — |
| `mulib-browser-environment.h` | Environment settings metadata and conservative secure-exposure predicate. | Incumbent/current/relevant settings, origin/URL and execution integration. | — |
| `mulib-browser-global.h` | Feature-gated global installation through host callback. | Window/Worker globals, actual JS descriptors and exposure. | — |
| `mulib-browser-scriptload.h` | Recognize classic JavaScript MIME types and module type. | Fetch, script preparation, MIME sniffing, integrity and execution. | — |
| `mulib-browser-modulemap.h` | Exact URL/type cache with fetching/ready/failed state. | URL normalization, import maps, module records, dependency cycles and async fetch. | — |
| `mulib-browser-scriptqueue.h` | Choose ready async or parser-blocking work, or ordered defer after parse. | Stylesheet blocking, module dependencies, task source and actual execution. | `html-script` |
| `mulib-browser-subresource.h` | Classify common tag/attribute pairs into resource destinations. | Discovery from CSS/srcset/modules, scheduling, policies and network. | — |
| `mulib-browser-lifecycle.h` | Monotonic loading/interactive/complete document readiness transition. | DOMContentLoaded/load sequencing, load blockers and unload semantics. | — |
| `mulib-browser-history.h` | Bounded session history push and signed traversal. | Replace, joint history, navigation, BFCache and serialized state. | — |
| `mulib-browser-documentstate.h` | Active/inactive/discarded lifecycle with irreversible discard. | Fully active documents, BFCache, freezing and resource cleanup. | — |
| `mulib-browser-frameclock.h` | Caller-clocked frame tick with nondecreasing timestamp and sequence. | Refresh scheduling, requestAnimationFrame and lifecycle integration. | — |
| `mulib-browser-observer.h` | Threshold crossing detection for intersection-style ratios. | Resize/IntersectionObserver geometry, registration and callback scheduling. | — |
| `mulib-browser-viewport.h` | Validated viewport dimensions and bounded scroll offsets. | Zoom, visual viewport, screen metrics, events and layout. | `css-overflow` |
| `mulib-browser-input.h` | Validated pointer input dispatch to host hit-test and event callback. | Trusted input, focus, default actions, capture and keyboard. | `web-input` |
| `mulib-browser-activation.h` | Transient/sticky activation timestamp, expiry and consumption. | Trusted input integration, propagation and HTML activation behavior. | — |
| `mulib-browser-profile.h` | Explicit profile ID, private mode and persistence policy. | Directory management, origin storage, profile locks and privacy. | — |
| `mulib-browser-download.h` | Bounded byte progress and terminal finish/cancel state. | Filename sanitization, network/storage providers and permissions. | — |
| `mulib-browser-protocolhandler.h` | Scheme validation and host callback dispatch by exact ASCII case-insensitive scheme. | Custom protocol permissions, navigation integration and security. | — |
| `mulib-browser-process.h` | Explicit process spawn/stop provider with lifecycle and capability token. | Real OS sandbox, process monitoring, crash handling and IPC. | — |
| `mulib-browser-broker.h` | Explicit capability mask gate and bounded provider request dispatch. | Unforgeable capabilities, IPC validation, sandbox and auditing. | — |

## Renderer protocol (15) — P0/P1

| New header | Implemented bounded subset | Remaining / integration work | Additional staging dependencies |
|---|---|---|---|
| `mulib-browser-nodeid.h` | Monotonic nonzero node IDs with overflow prevention. | Per-document allocation, generation IDs and DOM lifetime mapping. | — |
| `mulib-browser-journal.h` | Owned bounded event journal with monotonic sequences and copied payloads. | Retention/compaction, multi-thread delivery, schema and snapshot integration. | — |
| `mulib-browser-stylestream.h` | Computed style property payload publication with owned bytes and fixed staging channel. | Typed computed-value schema and invalidation integration. | `browser-journal` |
| `mulib-browser-eventstream.h` | Dispatched event payload publication with owned bytes and fixed staging channel. | Event phase, target/currentTarget, cancellation and retargeting schema. | `browser-journal` |
| `mulib-browser-paintstream.h` | Backend-neutral paint command payload publication with owned bytes and fixed staging channel. | Drawing command schema, clipping, resource handles and ordering. | `browser-journal` |
| `mulib-browser-accessibilitystream.h` | Accessibility node update payload publication with owned bytes and fixed staging channel. | Semantic tree diffs, roles, relations and accessibility integration. | `browser-journal` |
| `mulib-browser-resourcestream.h` | Resource lifecycle payload publication with owned bytes and fixed staging channel. | Resource MIME/status/handle schemas and loading integration. | `browser-journal` |
| `mulib-browser-storagestream.h` | Storage mutation payload publication with owned bytes and fixed staging channel. | Partitioning, redaction, quota and storage event integration. | `browser-journal` |
| `mulib-browser-geometryquery.h` | Explicit synchronous geometry provider with finite rectangle validation. | Layout flush, transforms, fragmentation and renderer synchronization. | — |
| `mulib-browser-diff.h` | Emit changed, added and removed stable-ID/version records between snapshots. | Tree ordering, payloads, duplicate validation and incremental reconciliation. | — |
| `mulib-browser-checkpoint.h` | Capture journal sequence, document and frame identifiers. | Atomic DOM/style/layout snapshot, quiescence and retained payload. | `browser-journal` |
| `mulib-browser-replay.h` | Ordered replay with optional contiguous-history validation. | Capture nondeterministic inputs, timing, deterministic execution and persistence. | `browser-journal` |
| `mulib-browser-subscription.h` | Channel-filtered journal replay with persistent sequence cursor. | Async queues, backpressure, unsubscribe and concurrent delivery. | `browser-journal` |
| `mulib-browser-wire.h` | Versioned little-endian event envelope with checked payload length, encode and decode. | Schema evolution, canonical payloads, authentication, transport and incremental decoder. | — |
| `mulib-browser-renderer.h` | Capability negotiation and versioned event provider attachment with reentry guard. | Renderer synchronization, geometry, resources, input, failure recovery and security. | `browser-wire` |

## Existing kernels to extend (not included as replacements)

These are upstream files, not new names. The swarm must read their real contracts and source before integrating the additions.

| Upstream family | Required change |
|---|---|
| `microjs`, `minivm`, MicroJS collector, `gc`, `gc-roots` | Integrate object model, abstract operations, exceptions, full grammar, suspension, standard built-ins, active-frame roots and cross-heap tracing; preserve tested behavior and public ownership rules. |
| `microjs-promise`, `microjs-module` | Real ECMAScript promises/jobs; module parse/link/evaluate, live bindings, cycles, dynamic import and top-level await. |
| `html-tokenizer`, `html-treebuilder`, `html-dombridge`, `html-textstream` | Use the actual WHATWG tokenizer and insertion modes, direct native DOM construction, resumable parser-blocking script execution and character-reference decoding. |
| `dom`, `dom-query`, `dom-mutation`, `dom-range`, `domserialize`, `jsdom` | One native tree, node lifetimes, actual selector/traversal support, live UTF-16 ranges, mutation hooks and platform-object wrappers. |
| `webidl`, `webidl-runtime`, `webidl-bindgen` | Generate executable bindings with type conversion, descriptors, overloads, inheritance, exposure and callback/error semantics. |
| `css-tokenizer`, `css-parser`, `css-selector`, `css-cascade`, `css-computed`, `css-box`, `css-flex`, `css-grid`, `css-layoutstream` | Correct CSS grammar, selector matching on native DOM, full cascade, computed values, layout and geometry events. |
| `uri`, `url`, `urlcanon`, `browser-origin`, `browser-realm` | Adopt WHATWG URL and origin semantics while preserving intentionally strict outbound policy; support opaque origins, storage keys and site relationships. |
| `http1`, `http2`, `http3`, `quic`, `tls`, `fetch`, `fetch-policy`, `browser-fetch` | Authenticated bounded transport, HPACK, HTTP/2 session, Fetch request/response/CORS, policy enforcement at resolved peers and redirects. |
| `browser-cookiejar`, `cookie`, `cookiejar`, `browser-cache`, `webstorage` | Cookie authorization, SameSite/HttpOnly/partitioning, cache-control/Vary/revalidation, persistent origin-scoped storage. |
| `browser-engine`, `browser-documentload`, `browser-navigation`, `browser-eventloop`, `webtimers` | Compose an asynchronous living document and task model with browsing contexts, scripts, resources, timing and lifecycle. |
| `browser-sandbox`, `browser-permissions`, `browser-limits`, `sandbox-process`, `sandbox-profile`, `capbroker` | Integrate actual enforceable OS isolation and capability policy; enforce preemptive resource limits. |
| `browser-stream`, `browser-tokenstream`, `browser-domstream`, `browser-layoutstream`, `browser-networkstream`, `browser-executionstream`, `browser-snapshot` | Canonical typed event schema, stable IDs, sequence/cursor contracts, consistent snapshots, backpressure and external renderer integration. |

## Remaining integration requirements

Registration is now recorded in `MANIFEST.yaml`; do not reintroduce a separate additions fragment or append this Markdown verbatim to the manifest. Add actual manuals, examples, ownership and failure tests, build targets and conformance ledgers. Reconcile staging identifiers, generated data, shared helper types and include graph with upstream. Keep unsupported functionality explicit. No network, script or device feature should be exposed to untrusted content until the appropriate gates pass.
