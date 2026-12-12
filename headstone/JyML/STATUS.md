# JyML implementation status

## Stage 1 — Language contract and frontend: Gate passed

- `docs/grammar.ebnf`, `docs/language.md`, `README.md`: documented the
  source grammar, precedence, module layout, evaluation order, locations,
  embedded lexer modes and AST output.
- `src/Lexer.am8`, `src/Parser.am8`: implemented the located frontend in
  Amalgam8, including nested ML comments and interpolation. `src/host.cpp`
  supplies byte input, storage, and JSON transport.
- `scripts/jymlc.py`, `Makefile`: added `--emit-tokens`, `--emit-ast`, located
  frontend diagnostics and the cumulative `check-1` target. The original CLI
  still lowers the executable subset through the checked SDK.
- `tests/check_frontend.py`, `tests/frontend.jyml`, `tests/frontend.tokens`,
  `tests/frontend.ast`, `tests/surface.jyml`: added deterministic snapshots,
  positive and malformed inputs, atomic-output checks, and a Node execution
  fixture. The original `tests/check.sh` still exercises the bootstrap.

Verification:

| Command or run | Result |
|---|---|
| `make clean && make check` before changes | Bootstrap passed. |
| `make clean && make -j2 check CXXFLAGS='-Wall -Wextra -Wpedantic'` | Clean, warning-free build; bootstrap and Stage 1 gate passed. The bootstrap AMIR replay matched and Node ran both execution fixtures. |
| `python3 -m unittest discover -s tests` in `cornerstone/Amalgam8/SDK` | All 37 tests passed before and after the changes. |
| Run `build/jymlc` by absolute path from `/tmp/opencode` | `--check`, both JSON modes and JS compilation succeeded; Node verified `answer === 42n` and `ready === true`. |
| Native parser built with UBSan; 500 seeded byte and token-like inputs in each output mode | No sanitizer failures; each run emitted valid JSON or a diagnostic with no partial output. |

No known Gate 1 failures. Typing, linking and execution of the expanded
syntax remain in later stages. Node, CSS and XPath literals are represented
as raw text and located JyML holes at this stage; their inner grammars
and runtime semantics remain open.
