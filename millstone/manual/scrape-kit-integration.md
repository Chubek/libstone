# Scraping extension pack: integration and contracts

These modules provide bounded extraction and scheduling primitives. See
[`SCRAPING_COMPLETION.md`](../SCRAPING_COMPLETION.md) for verified behavior and
the remaining integration and conformance work.

## Building from C and C++

Most of the pack is `static inline` in both C11 and C++11. For the APIs below,
C++ consumers link one C11 translation unit per group with the listed export
switches defined before including the relevant headers. C callers can still use
the default header-only mode.

| Headers | C export switches |
| --- | --- |
| `mulib-scrape-federated.h` | `MULIB_SCRAPE_FEDERATED_EXTERNAL` |
| `mulib-scrape-validate.h` and `mulib-scrape-provenance.h` | `MULIB_SCRAPE_VALIDATE_EXTERN`, `MULIB_SCRAPE_PROVENANCE_EXTERN` |
| `mulib-crawl-persistence.h` and `mulib-crawl-scheduler.h` | `MULIB_CRAWL_PERSISTENCE_EXTERNAL`, `MULIB_CRAWL_SCHEDULER_EXTERNAL` |

Use `mulib_crawl_scheduler_create` and `mulib_crawl_scheduler_destroy` for the
opaque scheduler type in C++. Both the FILE and memory snapshot APIs accept it.

## Common types and lifecycle

`detail/mulib-scrape-kit.h` defines `msk_view {p,n}` (borrowed explicit-length bytes), `msk_buf {p,n,cap}` (owned, NUL-terminated even for binary data), and helper operations. Initialize owning outputs with `{0}` in C or `{}` in C++ unless a specific init function is provided. Release using the corresponding free function, or `msk_free` for buffers and `free` for returned URL strings. Never shallow-copy owning objects. Buffers append on success; callers should use a fresh buffer for replacement. Do not pass an overlapping view into the same mutable output buffer. Callback outputs must be valid owned buffers, not borrowed data, and callbacks must not retain borrowed inputs. Public struct members are implementation state; do not mutate them except documented initial limits. Maximum allocation per vector/buffer is 64 MiB; the caller must additionally impose aggregate memory, runtime and workload limits. No global mutable state. Only the scheduler and independent federated tasks are intended for concurrent access; other shared instances require caller serialization.

## Document and extraction

- `mulib_scrape_ir_parse`: copies input, rejects NUL and malformed UTF-8, and builds a parent/child/sibling tree with explicit offsets. Node zero is the document root; `SIZE_MAX` is the absent node. `max_nodes` includes root/text, `max_depth` bounds element nesting (maximum 4096). Parse failure leaves old document intact. Node IDs and views expire on successful replacement or free.
- `mulib_scrape_ir_match`: supports tag, universal, ID and class selectors, including combined tag/class/ID without combinators. `mulib_scrape_ir_text` strips script/style/template/noscript/hidden subtrees, decodes common and numeric entities, normalizes ASCII whitespace and separates text nodes. `mulib_scrape_ir_json` serializes nodes with parent, offset, length, tag and attributes. This is a conservative lexical tree, **not** a WHATWG HTML5 parser; implied end tags, adoption agency/foster parenting, character encodings other than UTF-8, all named entities, CSS visibility and exact rendered whitespace are not implemented. Use native HTML/DOM adapters to extend it.
- `mulib_scrape_fingerprint_make` and `mulib_scrape_adaptive_find`: tag/ID/shape hashes and approximate class/text bitsets, weighted feature scoring with a selector bonus. Return 1 unique, 0 none/error, -1 ambiguous. Scores are heuristic, not calibrated probabilities. Hash collisions and changed content can reduce accuracy. Matching scans nodes and may repeatedly traverse subtrees; index/cache features for large pages.
- `mulib_scrape_repeated_find` and `_members`: matching immediate sibling tag/child-tag shape, not deep semantic clustering. `total` counts groups/members beyond caller capacity; inspect only entries actually written. `mulib_scrape_template_learn` learns variable leaf text paths common to provided record roots in one document; `_extract` checks the full tag path and emits positional JSON strings. It does not infer schema field names, optional fields or reordering. Prefer reviewed learned templates.
- `mulib_scrape_article_extract`: heuristic container ranking by cleaned text length, paragraph count, link density and semantic tag; no trained model or full article boilerplate extraction. `mulib_scrape_grid_extract` expands positive row/col spans into owned duplicated strings (up to 1,000,000 allocated cell slots), NULL marks empty slots. CSV escapes quotes and line endings; untrusted CSV opened in spreadsheets still needs formula-injection policy. No HTML5 table model, rowspan=0, full nested table text exclusion or header inference.
- `mulib_scrape_microdata_extract` emits scope, type and property statements with synthetic blank identifiers and nested scope links; does not support itemref, full element-dependent value semantics or base-URL expansion. `mulib_scrape_rdfa_extract` emits a subset of RDFa Lite using inherited about/vocab, typeof/property and resource/content; it does not implement full RDFa context, prefix/CURIE resolution, language/datatype or nested resource semantics. Callbacks receive temporary views and may receive partial statements before a subsequent failure; stage them externally for atomic publication.

## Engine, crawling and search

- `mulib_scrape_engine_run` requires a host allow callback and a transport callback; transport owns DNS/TLS/redirect/credential policy and must enforce streaming byte limits before allocation. The engine only checks requested URL, HTTP status, returned size, parse bounds and stage limits. It does not open sockets, execute scripts, or guarantee SSRF protection. Connect it to MuLIB Fetch or Prowse after separately authorizing all redirect destinations, resolved IPs and session access. Host must ensure transport output is HTML; Content-Type is not represented in this minimal interface.
- `mulib_scrape_pipeline_run` applies ordered callbacks to prior bytes and a borrowed document context; stage failure preserves output but cannot roll back callback external effects. It reports the failing stage index if provided. This is a linear pipeline, not a distributed execution graph.
- `mulib_scrape_pagination_next` chooses rel=next before caller selector, decodes href, strips fragments, resolves a conservative HTTP(S) URL subset. Cross-origin results require a fresh authorization. `_visit` tracks visited URLs up to `limit`. `_scroll` calls a driver until count is stable, returns 1 stable, 2 exhausted budget, 0 failure. No browser scrolling occurs without a callback. URL normalization does not implement full WHATWG/RFC behavior, IDNA, default-port equivalence or query normalization.
- `mulib_crawl_scheduler_init`: initialize fresh storage. Clock is caller-defined monotonic milliseconds; all callers must use the same clock. Queue states: 0 queued, 1 active, 2 succeeded, 3 exhausted. `_enqueue` returns 1 inserted, 2 duplicate, 0 failed. `_take` returns an owned lease URL and token, with host-specific concurrency and start spacing. `_finish` rejects expired/stale leases; retry times use saturating arithmetic. Destroy only when worker calls stop. No background threads; worker pools use take/finish. The spinlock is intentionally simple; the queue scans jobs and should be replaced with indexed queues and blocking wakeups for large frontiers. Host grouping is literal hostname, not registrable domain or DNS identity; URL validation is not a security boundary.
- `mulib_crawl_persistence_encode/decode`: snapshot contains magic `MULCRAW1`, little-endian 64-bit configuration/domain/job fields, length-prefixed strings and SHA-256 trailer. Decode verifies digest and structural constraints, then replaces an initialized scheduler while all workers are stopped. Active jobs become queued or exhausted, with old tokens fenced. Stored times must be in the same timebase; reboot/clock rebasing is not implemented. FILE helpers do buffered I/O, not atomic rename/fsync, WAL, crash-consistency or authentication; host owns those. Do not load untrusted snapshots as authorization to fetch.
- `mulib_scrape_federated_run`: maximum 64 providers; per-provider result limit; C11 threads dispatched in bounded batches (serial fallback when unavailable). Callback contexts must be thread-safe if shared. Failed providers are reported in a bit mask, successful responses merge by fragment-stripped URL and weighted maximum score, ties sort lexically; truncate to final limit. All-failure leaves output unchanged. Provider calls are synchronous, so deadline/cancellation/network policy belongs to each callback. No provider credentials or real network calls are supplied.

## Monitoring, provenance, validation

- `mulib_scrape_monitor_update` owns exact snapshot bytes, reports 2 changed, 1 same, 0 failure and contiguous byte change range (common prefix/suffix). `_document` monitors normalized text. It does not retain historical revisions or perform semantic tree diffs.
- `mulib_scrape_sha256`: standard SHA-256, one-shot. Provenance records document digest, byte-span digest and lineage hash incorporating label, method and optional parent digest. `make/verify` provide tamper detection against an independently trusted digest, not signatures, authenticity, factual correctness, or chain-of-custody proof. Reuse existing audited MuLIB SHA-256 on integration.
- `mulib_scrape_validate_fields`: checks schema duplication/validity, known/unique/required fields, UTF-8, length, Boolean, conservative HTTP(S) URL and bounded decimal numeric values. Integers must fit `long long`; bound comparison uses double and real conversion uses the C locale. Evidence-required fields must exactly equal the raw source span and validate label/method/parent. No general JSON Schema, nested fields, exact currency decimal arithmetic, locale conversion or transformed evidence support. `bad` is a field or schema index depending on return code; use the enum.

## Integration gates

Run the C11 and C++11 header, fixture and linkage checks with
`make check-scrape-kit`. Set `CC=clang CXX=clang++` to use Clang, or specify
sanitizer flags in both `CFLAGS` and `CXXFLAGS`. The transport in the focused
engine test is a deterministic fixture. Live browsers and public websites have
not been tested by this target.
