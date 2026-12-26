# Standalone record and variant service

`quoinstone::document::records::Service` is a per-document environment. Compile
`records.cpp` as C++17 and create one Service per document. `bind`, `lookup`,
`eval` and `Value` are the public API; errors throw `records::Error`.

The input to `eval` is a **byte-oriented expression grammar**, not a TeX
implementation or a macro expander. It accepts exactly one expression with
brace-delimited arguments (spaces between arguments are ignored):

```tex
\record{{name}{\text{Ada}}{status}{\variant{Some}{{\text{ready}}}}}
\variant{None}{}
\get{\var{person}}{name}
\own{\var{person}}{name}
\set{\var{person}}{name}{\text{Grace}}
\prototype{\var{person}}{\var{base}}
\receive{\var{person}}{self}{{name}{n}}{\var{n}}
\case{\var{option}}{{None}{}{\text{absent}}{Some}{{x}}{\var{x}}}
```

Record and variant lists consist of successive brace groups: field/name pairs,
expressions, and tag/bindings/body triples respectively. Receive is a lexical
binding of the original receiver and selected (possibly inherited) fields;
case binds payload values positionally and evaluates only the selected body.
Names are ASCII-style identifiers (letters/underscore then alphanumeric or
underscore); there is no wildcard or static exhaustiveness check. Text preserves
its group contents verbatim, including backslashes and nested braces. During
brace matching `\{`, `\}`, and `\\` are not structural. TeX category codes,
comments, expansion and arbitrary token lists are not interpreted. Host code
should not treat this as a secure TeX parser or automatically execute text.

Records are shared mutable identities, not structural copies. `fields()` and
`own_field` inspect only own slots; `field` delegates through prototypes.
`set_field` shadows an inherited slot, `erase_field` exposes it again, and
`set_prototype` validates cycles before updating. `clear_prototype` removes the
link. Dynamic changes are visible to aliases and descendants. Missing slots,
wrong kinds, cycles, duplicate names, arity mismatches and limits are errors.
The host C++ API is trusted: parser limits apply to eval, not all externally
constructed object graphs. Prototype traversal has a 4096-object hard limit.
Expression side effects are not rolled back if a later error occurs.

Quoinstone's `functions.cpp` uses the same value representation for TeX-native
closures, records and variants. Its `\qsend` expression supplies the original
receiver to inherited curried methods, and `\qreceive` binds selected fields.
See `quoinstone/README.md` for the integrated TeX expression syntax. The
standalone service syntax above is a separate C++ API.

Record slots own their values through shared pointers. In the standalone service, arbitrary slot cycles
(e.g. storing an object in its own field, or closure captures back to records)
can leak; prototype cycles alone are rejected. Hosts should avoid or explicitly
break such cycles, or add tracing garbage collection. Instances are not
thread-safe. The integrated function evaluator tracks its document-owned
records and clears their slots at teardown, including closure cycles. Neither
interface provides static ADT declarations or static exhaustiveness checks.
