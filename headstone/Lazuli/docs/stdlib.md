# Bundled standard library profiles

The optional Lazuli standard-library registry is implemented by
`include/lazuli/stdlib.hpp` and the dependency-free text, digest, and JSON
algorithm headers. The default `Session` installs the registry; embedders
building a custom `Interpreter` may call `install_stdlib(registry)` themselves.

This is an independently implemented **bounded subset of Ruby 3.3's
standard library**, not a complete MRI stdlib port. No MRI runtime, Ruby
gems, dynamically linked JSON/digest library, or shell subprocess is
required for these modules. RubySpec files under
`.aux/sources-of-truth/ruby/spec/library` informed the behavior vectors
(in particular base64, digest, CSV, Shellwords, Date/Time, URI, Prime,
StringIO and Pathname). The entire RubySpec suite is not claimed to pass.

| Feature | Implemented operations |
| --- | --- |
| `base64` | strict, multiline, permissive, URL-safe encode/decode; strict padding and unused-bit checks |
| `digest` | MD5, SHA-1, SHA-256, SHA-384, SHA-512 one-shot binary/hex/base64 and mutable incremental buffers, reset, lengths; digest/md5, digest/sha1, digest/sha2 aliases |
| `json` | UTF-8 checked recursive parse and generate/dump/load/pretty_generate; arbitrary integers within VM limits; string/symbol keys; Unicode surrogate-pair validation; nesting/cycle checks; symbolize_names and max_nesting options |
| `csv` | quoted CSV parse/parse_line/generate_line with one-byte col_sep, CR/LF/CRLF, doubled quotes, nil empty unquoted cells and empty String quoted cells; block parse |
| `shellwords` | split with single/double quoting and backslash escaping; shellescape; join; Array/String methods; no process execution |
| `cgi` | form and URI-component percent encode/decode, five basic named HTML entities and apostrophe |
| `uri` | ASCII URI parser for general/http/https/ftp/file components, basic port/userinfo/host/path/query/fragment, request_uri, WWW form pair encode/decode |
| `abbrev` | unique prefixes and exact words, optional String prefix filter |
| `set` | construction, insertion/removal, membership, cardinality, collection, each, union/intersection/difference, equality/subset |
| `prime` | deterministic signed-64-bit primality, factorization, enumeration with a bound or first(n); Integer methods |
| `math` | numeric transcendental functions, sqrt/cbrt, gamma/erf, logarithms, hypot, frexp/ldexp, PI/E; available without require |
| `stringio` | shared mutable backing String, r/w/a and + modes, read/write/gets/each_line/readlines/seek/pos/rewind/truncate/size/lineno/close; text LF and explicit separator |
| `date` | modern proleptic Gregorian dates years 1–9999, civil/day-number, ISO parse/format, day arithmetic, weekday, leap, comparison |
| `time` | UTC clock and explicit-zone ISO8601 conversion, Unix seconds/microseconds, UTC civil constructors/accessors/arithmetic; available without require |
| `pathname` | lexical path composition/cleanup, basename/dirname/extname, relative path, predicates, capability-checked expansion/realpath/read/entries |
| `fileutils` | pwd/getwd, mkdir/mkdir_p, bounded regular-file cp, empty-directory rmdir |
| `securerandom` | Unix OS random bytes, hex, base64, URL-safe base64, UUID v4 |

Important limitations:

- Collection limits, VM instruction budgets and the stdlib's 16 MiB text
  bound apply. Digest's instance APIs buffer the message (bounded), rather
  than storing a compression-state object. MD5/SHA-1 are legacy compatibility
  digests and must not be used for collision-resistant security.
- No Ruby encoding metadata is attached to binary strings. Parsing/generating
  JSON requires valid UTF-8. CSV options beyond a one-byte column separator,
  custom converters/headers, streaming files and liberal parsing are absent.
  URI has no network operations, setters/resolution, or complete RFC
  validation. CGI's HTML handling covers the named entities listed above, not
  all numeric/entities or encodings.
- Date does not implement the historical Julian/Gregorian reform or the full
  MRI DateTime/strftime/strptime grammar. Time normalizes explicit input
  offsets to UTC and supports up to microsecond storage; Float-based arithmetic
  follows native floating precision. No timezone database, local DST, leap-second
  model or arbitrary date/time precision is provided.
- Set uses Ruby-style strict value equality but not all Hash coercion or custom
  object hash/eql dispatch semantics. Prime's numerical API currently caps
  arguments at signed 64 bits. StringIO has no file descriptor, binary mode,
  full IO encoding model or Enumerator-returning calls without a block.
- Host filesystem and clock methods are disabled unless the embedding grants
  `Capability::Filesystem` or `Capability::Clock`. SecureRandom explicitly
  requires `Capability::Random` and reads the Unix OS entropy source; unsupported
  hosts fail explicitly. A capability is a host policy switch, not an OS
  sandbox. Pathname lexical operations do not require host filesystem access.
- Entire absent libraries, including network clients/servers, OpenSSL, YAML/Psych,
  Zlib, DRb, Ripper, RubyGems, ERB, native extension loading, thread/monitor,
  and other unlisted APIs remain unsupported. Unknown required features fail
  rather than silently pretending to be loaded.

## Verification

`tests/stdlib.cpp` uses the real registry interface to test algorithms,
error cases, storage mutation and denied capabilities. `tests/stdlib_vm.cpp`
runs representative source expressions through the actual frontend, bytecode,
verifier and interpreter. Neither test fixture substitutes MRI for Lazuli.
