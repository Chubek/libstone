# GitKat kernel foundation

Millstone supplies native C11 object storage, file formats, algorithms and
protocol framing. The future GitKat SDK can compose them without linking
libgit2 or invoking Git. The interoperability test suite uses upstream Git
as an independent oracle. The original CLI and in-memory VCS kernels retain
their existing contracts.

## Integration

Define `MULIB_IMPL_<MODULE>` in one implementation translation unit for
every module used and its dependencies. The test implementation at
`tests/test_gitkat_kernels.c` provides a complete native selection.
For POSIX file operations, compile with `_XOPEN_SOURCE=700` (or equivalent
feature-test macros). Public declarations support C linkage in C++ consumers.
All paths to Git administrative directories and their parents must be trusted.
Check the return value of each API. Most routines return 1 for success and 0
for failure. The headers document exceptions, bounded inputs, callback
contracts and borrowed views. Outputs using `mulib_buffer_t` append, and
buffers must be initialized and freed by the caller. The APIs take explicit
object widths of 20 or 32 bytes where the underlying format allows it.

## Implemented primitives and current limits

| Kernels | Current behavior and limits |
| --- | --- |
| zlib, vcsoid, vcsobject, vcsdelta | Bounded zlib framing, SHA-1/SHA-256 object IDs, canonical framing, Git copy/insert delta codec. Delta encoder uses common prefix/suffix matches. No preset compression dictionaries or SHA-1 collision detection. |
| vcsloose, vcsodb | Verified loose reads and writes and pluggable read/write callbacks. Caller manages directory creation, pack lookup orchestration and alternates. |
| vcstree, vcstag, vcscommitread | Tree and annotated tag codecs plus commit header traversal, including continued signature headers. Does not verify signatures. Tree encoder requires sorted entries. |
| vcspackreader, vcspackidx, vcsmidx | Native compressed PACK v2/v3 scanner, OFS_DELTA and REF_DELTA reconstruction, optional thin-pack base callback, v2 pack-index codec and standalone v1 MIDX lookup. Scan buffers inflated objects, and caller supplies object and byte limits. No chained MIDX or random-access pack cache. |
| vcsbitmap, vcsalternates | Read EWAH bitmaps, BITM header and entries, alternate object path enumeration. The caller combines XOR bitmaps and follows alternate databases; quoted alternate paths are rejected. |
| atomicfile, lockfile, vcsrefs, vcspackedrefs, vcsreflog, vcstransaction | Exclusive lockfiles, synchronized file contents and atomic renames, direct/symbolic lookup, packed-ref fallback, reflog record codecs, prelocked multi-ref CAS. Parent directories must exist. Reflog persistence and packed-ref mutation are caller operations. Directory fsync and all-or-nothing transaction recovery across multiple renames are not provided. Partial commits report the number of successful renames. |
| vcsreftable | Read v1/v2 header/footer and uncompressed reference blocks, including direct, peeled and symbolic records. Full table-stack lookup, writer, compacting and compressed log records remain future work. |
| vcsconfig, vcsdiscover, vcsworktree | Section/key/subsection parsing, quoted values, continuations; repository discovery and commondir paths. Includes, all historical config syntax, linked worktree creation and ownership checks are outside these APIs. |
| vcsindex, vcscachetree, vcssplitindex | Read index v2–v4, write index v2, cache-tree nodes and split-index link masks. Extension callbacks must handle required extensions. Split-index reconstruction and extension writing remain caller responsibilities. |
| wildmatch, vcsignore, vcsattributes, vcspathspec | Bounded wildcard matching, relative ignore rules, attribute visitation and common pathspec magic. Parent ignore precedence, attribute macros, quoted patterns, POSIX character classes and complete Git wildmatch/pathspec behavior remain incomplete. |
| vcsfilter, dirscan, vcscheckout | EOL conversion, bounded POSIX directory traversal, safe exclusive regular-file checkout with directory-relative no-follow opens. No external filters, symlink checkout, overwrite, or checkout transaction. Directory scanning assumes a stable filesystem. |
| myers, patiencediff, histogramdiff | Myers minimal edit script with explicit trace budget, unique/low-frequency anchored heuristic diffs. The latter are patience/histogram-style algorithms and need further work for exact upstream Git output. |
| diff3, similarity, vcsrename, vcsmerge, vcspatch | Bounded single-region three-way buffer merge, byte histogram scoring, greedy rename pairing, per-entry merge decisions and extended patch metadata parsing. Full multi-region text merge, tree merge orchestration and Git binary patch encoding/application are not implemented. Existing unidiff handles exact text hunks. |
| vcsrevparse, vcsrevwalk, vcsmergebase, vcscommitgraph, vcsblame | Parent suffix resolution, bounded BFS, common ancestor selection, single commit graph lookup and parent edges, one-parent blame transfer. Complete revision grammar, topological/date ordering, split graphs and multi-parent blame orchestration remain future work. |
| vcsprotocol, vcssideband, vcsnegotiation, vcssmarthttp, vcsbundle | Packet framing, v2 requests, side-band data, basic want/have/deepen/done arguments, service URL and media-type construction via an injected HTTP exchange, bundle header codec. Full fetch/receive state machines, SSH authentication, HTTP/TLS adapter, shallow boundary calculation and push are not implemented by these primitives. |
| vcsfsck, vcsrepack | Verify individual object identity and basic structure, dependency callbacks, produce compressed non-delta pack from ODB. Full repository connectivity, pruning, delta selection and transactional pack replacement are caller responsibilities. |

## Validation

Run `make check-gitkat` in Millstone. It compiles the complete kernel set
with the repository's C11 warning flags and exercises native APIs. It creates
temporary Git repositories and compares generated pack-index bytes to
upstream Git for offset-delta and reference-delta packs. It also checks
real index v2/v4, MIDX, commit graph, reachability bitmap, split-index masks
and, when supported by the installed Git, reftable reference blocks.
No repository used by the developer is modified by the tests.

Use bounded input limits for untrusted objects. SHA-1 compatibility does
not constitute an authentication mechanism. These are building blocks,
not a complete Git-compatible application.
