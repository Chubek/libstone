# Polyhedral core

Build and run:

```
cc -std=c11 -Wall -Wextra -Werror -I novostone/MLVM/include \
  novostone/MLVM/tests/polyhedral/test_polyhedral.c \
  $(pkg-config --cflags --libs isl) -o /tmp/opencode/mlvm-polyhedral-test
/tmp/opencode/mlvm-polyhedral-test
```

The header uses native libisl, including symbolic/unbounded relations; it is
header-only but is not dependency-free. The API accepts borrowed ISL objects
and returns owned objects. The implementation covers core domain/map
normalization, restricted accesses, dependence composition, legality, closure,
footprints, explicit transformations, scheduling and AST generation. ISL
operations can return errors, and closure can be inexact; callers must check
both result and exactness. Dependences deliberately do not model execution
order or last writers, matching the source.

`mlvm_polyhedral_scop_reasons` exposes the source SCoP checks as a bitmask;
NULL accesses mean missing, while an empty map is a supplied access relation.
`mlvm_polyhedral_visit_bands` traverses schedule bands in preorder with the
same tree depth as the source report. Its borrowed node supplies the partial
schedule, permutability and per-member coincidence flags through ISL; as in
the source, coincidence is used for both parallel and vector candidates and
is not an independent dependence proof. A callback can stop with an error.

Not implemented: JSON kernel envelopes and parsing diagnostics, named partition
reports, parameter-context reports, serialized schedule-band and parallelism
summaries, optional Python Polly probing, and operation dispatch.
ISL primitives can be used by callers for lower-level set/map summaries.
