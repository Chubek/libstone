# SDK example fixtures

Small, dependency-free inputs for the Amalgam8 language adapter. They come in
pairs: an `.am8` source file written in the documented structured subset, and
its hand-written AMIR (`.amir.json`) equivalent. See `../../docs/adapter.md`
(section 2) for the AMIR format and `../docs/AMIR.md` for the exact `.am8`
forms the front-end accepts.

| fixture     | `.am8` source        | AMIR JSON               |
| ----------- | -------------------- | ----------------------- |
| minimal     | `minimal.am8`        | `minimal.amir.json`     |
| arithmetic  | `arithmetic.am8`     | `arithmetic.amir.json`  |

- **`minimal.*`** — a single `int minimal_answer(int x)` function returning
  `x + 40`. The smallest end-to-end example (created by the SDK lead).
- **`arithmetic.*`** — a richer `arithmetic` library with six declarations:
  a pointer type alias (`IntPtr`), a compile-time constant (`LIMIT`), a `Pair`
  record, and three functions (`add`, `square`, `accumulate`). It exercises
  structured types, prefix operators and every statement kind
  (`block/let/set/if/while/return/expr`). The `.am8` and `.amir.json` files
  describe the same declarations in the same order.

## Rendering the fixtures

Run these commands from the repository root with the SDK on `PYTHONPATH`:

```sh
export PYTHONPATH=cornerstone/Amalgam8/SDK

# AMIR JSON -> C header
python3 -m am8sdk adapt --target C \
    cornerstone/Amalgam8/SDK/examples/minimal.amir.json

# .am8 source -> C header (uses the .am8 front-end), written to a file
python3 -m am8sdk adapt --target C --from-am8 \
    cornerstone/Amalgam8/SDK/examples/arithmetic.am8 -o /tmp/arithmetic.h

# list available targets / validate the whole catalog
python3 -m am8sdk targets
python3 -m am8sdk validate
```

Or from Python:

```python
import am8sdk as a

D = a.default_targets_dir()
t = a.load_target(D, "C")
p = a.load_paradigm(D, t.data["paradigm"])
amir = a.load_amir("cornerstone/Amalgam8/SDK/examples/arithmetic.amir.json")
print(a.adapt(amir, t, p))
```

Both fixtures are also consumed by the unittest suite in `../tests/` and by
the `amalgam8.adapter` ctest hook (`../tests/run.py`).
