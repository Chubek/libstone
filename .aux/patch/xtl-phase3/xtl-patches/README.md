# Xtl phase 3 — ten incremental implementation patches

Base: Chubek/libstone master, 058a346ec12af562446f1bf8ef66c9a1928ac240.

This is a partial implementation of the ten-workstream roadmap, not a complete Tcl 9.1 implementation. Apply the patches in numeric order from the repository root, on a clean dedicated branch:

```sh
git switch -c xtl-phase3
for p in /absolute/path/to/xtl-patches/*.patch; do
    git apply --check "$p" && git apply "$p" || exit 1
done
cmake -S cornerstone/Xtl -B build/xtl -DBUILD_TESTING=ON \
  -DXTL_PHASE3_REFERENCE_TCLSH=/absolute/path/to/tcl9.1/tclsh
cmake --build build/xtl -j
ctest --test-dir build/xtl --output-on-failure
```

The full series adds `cornerstone/Xtl/docs/phase3-patches.md` with limitations, commands and scope. No remote changes were made.

## Validation performed
- All ten patches applied sequentially to a sparse fixture reconstructed from exact GitHub source contexts at the base revision. This is not a full checkout.
- Isolated CFG verification: branch bypass rejected, correct dominance accepted, result bypass rejected, loop accepted.
- Isolated AOT emitter: generated C compiled with C17, strict warnings and UBSan; positive and negative integer results checked, overflow refused.
- Opt-in OO/generator Tcl fixture executed with local Tcl 8.6 (not Xtl).
- Differential runner self-tested with Tcl 8.6 on both sides: 32/32 cases; this is not Xtl conformance evidence.
- Python scripts passed syntax compilation.

Full Xtl build, CTest, upstream Tcl 9.1 conformance and real socket/FFI/kernel integration were not executed here: the container could not clone the full GitHub repository. Treat the patches as a reviewable implementation series requiring validation in your checkout.
