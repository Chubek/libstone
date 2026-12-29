# Verification

Checked on GCC 14.2.0, Linux x86-64, Python 3.12 and CMake 3.31.6.

- Default `make check`: passed actual Amalgam8 compiler generation, Lua VM
  integration, C11 native plugin, ZethaDB reopen/frequency/forget/locking,
  AST selection/expand/undo, Unicode grapheme editing, mouse tab selection,
  keyboard-only settings, async evaluation/cancellation, rendered bracket
  pair, native command and script directive data transport.
- Xtl-enabled `make check`: passed same checks plus real Tcl parsing,
  complete/incomplete classification, persistent Xtl state, puts capture,
  Xtl script directive registration and argument transport.
- Xtl built from repository with MEMTKX, TTyPack shell, isocline, JIT,
  baseline JIT, Dynamo and FFI disabled; bundled utf8proc enabled.
- Both generated executable variants were built. Tcl CLI --eval and
  multiline plain evaluation returned expected 42, persistent set/expr.
- Real PTY test: atomic multiline paste, Escape timeout, F1 settings,
  F5 tab, SGR mouse click, F2 split, eval, clean exit and termios restoration.
- Python SDK spec generator -> real native compiler, invalid header/factory
  rejection and quoting checks passed.
- ASan/UBSan core fixture: 1,000 editor/viewport iterations, streaming output,
  ZethaDB journal operations; passed with LeakSanitizer disabled. Optional
  language engines were not instrumented by this fixture.
- Installed Amalgam8 generator and runtime headers: independently relocated
  custom adapter compiled and executed without CCAMR or Xtl.
- Existing Amalgam8 CTests: 14/17 passed. The three remaining tests are
  packaging, interop and catalog: the existing BigInt bundle snapshot
  mismatch and stale Firestone CMake catalog fingerprint fail closed at
  the base. Relevant Firestone and catalog files are unchanged by this
  series. Those unrelated approvals were not altered.
- git diff --check passed. All 14 format-patches applied to a detached
  pristine checkout with git am --whitespace=error and exactly reproduced
  RESULT_TREE.

Scope: POSIX C++20 consumer framework, bounded editor and storage, real
language adapters. The Lua backend has cooperative VM cancellation; Xtl
evaluates synchronously. A full debugger is an optional adapter hook, not
implemented for either stock backend. No full vi/Emacs parity, remote session
sharing or process sandbox claimed. Native plugins and Xtl scripts are
trusted host code; history is private-permission plaintext, not encrypted.
