# Clause-indexed C11 conformance suite

`tests/c11_conformance/` is a small, clause-indexed suite of positive and
negative ISO/IEC 9899:2011 (C11) frontend cases. It complements
`tests/test_cephyr_c11_frontend.py`, which only checks character constants and
`_Static_assert` in member lists. The suite is driven by
`tests/test_c11_conformance.py`.

The suite is a **regression and diagnostics** suite. It is not evidence of C11
conformance; see [C11.md](../C11.md) for the implementation boundary.

## Running

```sh
python3 cornerstone/Cephyr/tests/test_c11_conformance.py \
    --cephyr build/cephyr-profiles-make/cephyr
```

The runner also accepts the driver as a positional argument and defaults to
`build/cephyr-profiles-make/cephyr` (resolved from the repository root) when
neither form is given. Useful options:

| Option | Meaning |
| --- | --- |
| `--filter SUBSTR` | run only cases whose id or clause contains `SUBSTR` (repeatable) |
| `--list` | print the selected cases and exit |
| `--verbose` | print driver output for failures |
| `--timeout SECONDS` | per-invocation timeout (default 60) |

The runner exits `0` only when every selected case matches its expectation,
`1` on any mismatch, and `2` on usage or setup errors.

## Case format

`tests/c11_conformance/cases.json` is the manifest. Every entry cites its C11
clause:

```json
{
  "id": "qualifiers/neg_discard_qualifier",
  "file": "qualifiers/neg_discard_qualifier.c",
  "clause": "6.5.16.1p1",
  "kind": "negative",
  "description": "Assignment must not discard a qualifier from the pointed-to type.",
  "expect": {
    "exit_nonzero": true,
    "code": "cephyr.semantic",
    "message": "incompatible object-pointer conversion"
  }
}
```

* **positive** — `cephyr -std=c11 -fsyntax-only` must exit `0` and emit no
  `error[...]` diagnostic. Type-level expectations are written in C with
  `_Static_assert` and `_Generic`, so they are checked by the frontend itself.
  A positive case may also carry an optional `ast` list of
  `{"path": [...], "equals": ...}` checks evaluated against
  `cephyr --emit-ast=json` output.
* **negative** — the driver must exit nonzero and emit the cited stable
  diagnostic code (for example `error[cephyr.semantic]`) plus the cited
  message fragment.
* **unsupported** — a documented implementation limit. The driver must still
  reject the construct with the cited diagnostic. The case is reported as
  `UNSUPPORTED` rather than `PASS`, and a mismatch is a failure so the
  documentation cannot silently drift.

## Coverage

| Directory | C11 clauses | Focus |
| --- | --- | --- |
| `declaration_specifiers/` | 6.7.2, 6.2.5, 6.7p3 | type-specifier multisets, `_Bool`, typedef redefinition, `void` objects |
| `integer_conversions/` | 6.3.1.1, 6.3.1.8, 6.4.4.1, 6.5.7, 6.6 | integer promotions, usual arithmetic conversions, constant types, shift result type, constant-expression constraints |
| `qualifiers/` | 6.7.3, 6.7.2.4, 6.3.2.1, 6.5.3.2, 6.5.16.1 | duplicate qualifiers, qualifier addition/discard, `_Atomic`, `restrict`, bit-field address |
| `storage_linkage/` | 6.2.2, 6.2.4, 6.9, 6.7.9 | `extern`, internal linkage, tentative definitions, static locals, file-scope `auto`/`register`, `_Thread_local` (unsupported) |
| `sequencing/` | 6.5.13, 6.5.14, 6.5.15, 6.5.17, 6.8.6.1, 6.8.4.2 | short-circuit `&&`/`||`/`?:`, comma, `goto` into VLA scope, duplicate `case`/`default` |
| `pointer_compatibility/` | 6.3.2.1, 6.3.2.3, 6.5.16.1 | `void*`, array decay, null pointer constants, object/function pointer compatibility, pointer/integer conversions |
| `composite_types/` | 6.2.7, 6.7.6.3, 6.7p3, 6.7.2.3 | composite array/function types, no-prototype compatibility, conflicting declarations, tag redefinition |
| `initialization/` | 6.7.9 | scalar braces, string initializers, brace elision, designated struct/array/union initializers, excess elements, out-of-range designators, static constant initializers |

## Known limits and unsupported cases

`storage_linkage/unsupported_thread_local.c` records that `_Thread_local` is
rejected with `error[cephyr.parse]: _Thread_local storage is unsupported`
(C11 6.7.1p1, 6.2.4p4). This is an implementation limit, not a conformance
claim.

The suite deliberately does not attempt:

* runtime evaluation order or sequence-point behaviour beyond constant
  expressions (the runner uses `-fsyntax-only`);
* undefined behaviour that C11 does not require a diagnostic for;
* library (clause 7) behaviour;
* cross-target execution, which needs the absent AArch64/RV64 toolchains.

`sequencing/pos_comma_operator.c` is a syntax-acceptance case only; the
sequence point it exercises is a runtime property that `-fsyntax-only` cannot
observe.

## Adding a case

1. Add a `.c` file under the appropriate directory, with a comment naming the
   C11 clause.
2. Add an entry to `cases.json` with a unique `id` of the form
   `<directory>/<stem>`.
3. Run the driver by hand to confirm the exact diagnostic code and message
   fragment before recording them.
4. Run the full suite; it must exit `0`.
