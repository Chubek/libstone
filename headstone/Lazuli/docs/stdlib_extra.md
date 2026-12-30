# Additional Ruby standard-library profiles

The `install_extra_stdlib(Registry&)` provider registers three require-able,
header-only libraries. They do not perform network requests or access host
files. Their compatibility scope follows the existing bounded Ruby runtime.

* `require 'strscan'` registers **StringScanner**. This implementation uses
  the runtime's actual bounded Regexp engine for `scan`, `check`, `skip`,
  `match?`, their until variants, `exist?`, `scan_full`, `search_full`,
  and capture retrieval. Byte-position tracking, UTF-8 `charpos`/`getch`,
  `get_byte`, `peek`, rest, beginning/end of input, `unscan`, reset,
  termination, string assignment and append are supported. The scanner
  retains its String, distinguishes consumed from matched bytes in search
  methods, and enforces the Regexp engine's state/step limits. String
  patterns are literal. The optional fixed-anchor setting anchors against
  the complete source; otherwise Regexp anchors observe the remaining
  substring. Named capture lookup and unsupported Regexp constructs follow
  the current core limitations; arbitrary String mutation between matches
  is not promised to reproduce MRI MatchData snapshots.
* `require 'ipaddr'` registers **IPAddr**. It parses strict dotted IPv4 and
  compressed/full IPv6 (also bracketed IPv6 and embedded IPv4), applies
  contiguous textual netmasks and CIDR prefixes, accepts bounded numeric
  addresses with an explicit family, supports containment and bitwise
  operators, full/short rendering, IPv4 mapped/compatible conversions,
  binary network order, reverse DNS name formatting (without DNS access),
  and exact arbitrary-precision integer conversion. Family values use the
  Linux/POSIX runtime convention AF_INET=2, AF_INET6=10; zones and platform-
  specific Socket binding are not supported.
* `require 'erb'` registers **ERB** and **ERB::Util**. The template compiler
  emits executable Ruby source from ordinary text, `<% code %>`,
  `<%= expression %>`, `<%# comment %>`, and escaped `<%%` tags. It bounds
  output and does not execute source as a side effect of compilation.
  `ERB#src` returns the generated source, `filename` is retained metadata,
  and `ERB::Util.h` / `html_escape` and `u` / `url_encode` provide bounded
  HTML/URL escaping. A host may explicitly call `Interpreter::eval` on
  generated source in a context it controls (including explicitly set locals
  and capabilities). `ERB#result` explicitly executes the compiled source in the interpreter's
  top-level context under its existing capabilities and budget.
  `result_with_hash` copies top-level local handles into a separate local
  scope and installs the hash bindings; explicit arbitrary caller Binding
  is not supported. Trim modes,
  custom buffer configuration, method generation and full ERB lexical
  delimiter behavior are not implemented.

`tests/stdlib_extra.cpp` exercises these providers through the actual
Lazuli interpreter, including a real Regex capture and scanner rewind,
IPv4/IPv6 masks and conversion, invalid-address rejection, and execution of
ERB-generated source (including a loop) in an explicitly chosen interpreter.
