# Building native Firestone DSLs

Link the C++20 interface target to enable the Firestone bindings in
`LibDSL.hpp`. The ordinary `Firestone::dsl` target and a standalone copy of
the header provide the typed registry without the Firestone operations.

```cmake
find_package(Firestone REQUIRED COMPONENTS native_dsl)
target_link_libraries(my_language PRIVATE Firestone::native_dsl)
```

For direct compilation define `LIBDSL_FIRESTONE=1` before including the
header, retain the sibling Firestone library directories and link with thread
support. Use the same configuration across translation units.

## A small layout language

Here a buffer contains pairs of integers and must end on an eight-byte
boundary. The host supplies the pair width operation. A surface macro
combines it with Firestone type layout and alignment.

```cpp
#include <LibDSL.hpp>
#include <iostream>

struct Machine : dsl::DSL<Machine, dsl::LanguageSynthesizer,
                          dsl::FirestonePrimitives>
{
  static void extend_native (dsl::native::Library &lib)
  {
    lib.bind<unsigned> ("machine.double", [] (unsigned bits) {
      if (bits > 4096) throw std::invalid_argument ("width too large");
      return 2 * bits;
    });
  }
};

int main ()
{
  auto language = Machine::synthesize (std::string_view{ R"(
    (language Machine
      (macro (buffer $bits $count)
        (memory.align (type.array-bytes (machine.double $bits) $count) 8)))
  )" });
  auto eval = Machine::native_library ().evaluator (
    { "memory.align", "type.array-bytes", "machine.double" });
  auto result = eval.evaluate (language.expand ("(buffer 16 3)"));
  std::cout << result.as_syntax ().dump () << '\n'; // 16
}
```

The [integration test](../tests/libdsl/native.cpp) also shows how to use
a domain type in place of an unsigned integer.

## Native extension contract

- Start from an empty `dsl::native::Library` or call
  `dsl::native::firestone_library()` without a mixin. Use `names()` to list
  registered operations in sorted order.
- `bind<Arg...>(name, callback)` takes a copyable, const-invocable callable.
  Argument types are values. The return type selects the output codec.
  Zero-argument functions use `bind(name, callback)`. Reserved and duplicate
  names are rejected.
- Specialize `dsl::native::Codec<T>` with `static T read(const dsl::SExpr&)`
  and `static dsl::SExpr write(const T&)`. Built-ins support syntax, atom
  text, booleans, decimal integers and nested vectors. The integrated mode
  adds BigInt and first-order terms. Strings encode as quoted atoms. Integer
  and boolean decoders reject quoted input. Lists can be built with
  `(list ...)` or passed as data with `(quote ...)`.
- Each evaluator snapshots the chosen registrations. `evaluator()` exposes
  everything, while `evaluator({})` exposes no native operations. A missing
  selection throws. All arguments decode before invocation. Native exceptions
  propagate. Captured references must outlive the evaluator.
- Treat native callbacks and their inputs as trusted. Evaluator work limits
  cover syntax and evaluation. They cannot interrupt native work such as
  grammar construction or bound memory used by a callback. Select operations
  explicitly and impose application-specific input limits for external data.

## Primitive reference

IDs and child indices start at zero. Integer arguments for sizes and IDs
must fit `std::size_t`. Graph sizes passed as explicit counts are capped at
4096. The operations create local library objects per call. Register a
callback capturing an application-owned session for persistent state.

| Operation and operands | Result |
|---|---|
| `bignum.gcd a b`, `bignum.lcm a b` | Nonnegative decimal result. Inputs accept up to 4096 characters each. |
| `compute.groups global local` | Three group counts for two triples under default device limits. |
| `concurrency.try-batch capacity items` | Lists of accepted and rejected items after nonblocking FIFO sends. Zero is unbounded. |
| `cps.same-signature widths1 widths2` | Whether two integer parameter lists have identical types in order. |
| `eqsat.cheapest a b` | Lowest unit-cost term after the caller asserts equivalence of the two terms. No equivalence proof is performed. |
| `front.errors tree` | Verification messages for a tree of `(kind text child...)` nodes. Empty text uses `""`. |
| `gfx.frame-bytes width height stride` | Required storage including padding for a four-byte pixel format. |
| `intrin.supported isa` | Host support for scalar, sse4, avx2, avx512 or neon. |
| `ir.topological count edges` | Topological node order for `(from to)` edges. |
| `isched.earliest count edges` | Earliest start cycles for `(from to delay)` dependencies, before resource constraints. |
| `isel.uses rows` | Operand occurrence counts. Each row lists earlier input node IDs. |
| `lr.accepts ebnf tokens` | LALR acceptance of terminal names. Unknown tokens return false. Grammar errors can throw. |
| `memory.align bytes alignment` | Size rounded up to a power-of-two alignment with overflow checks. |
| `meta.expand definitions tokens` | Identifier tokens expanded using `(name replacement)` object macros with literal replacements. |
| `object.mro definitions name` | Class linearization from `(class base...)` rows in base-first order. |
| `regalloc.intersection a b c d` | Intersection of half-open ranges as two endpoints or the empty list. |
| `rewrite.subterm term path` | Subtree of a term written as a leaf atom or `(operator child...)`. |
| `sema.scope scopes name` | Singleton list of the closest declaring scope ID or an empty list. Scope rows list names from outermost to innermost. |
| `synth.productive holes` | Structural productivity flags. Each hole lists alternative operand-ID lists. An empty operand list is a leaf production. |
| `trs.replace text lhs rhs steps` | Repeated leftmost replacement up to the step limit. Maximum 4096 steps and 1 MiB worst-case output. |
| `type.array-bytes bits count` | Storage for an array of integers under the default layout policy. |
| `vm.integer op a b bits` | VM arithmetic with `+`, `-`, `*`, `/` or `%`. Width zero selects arbitrary precision, 1–64 select checked fixed-width arithmetic. |
