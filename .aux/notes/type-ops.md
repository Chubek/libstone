In type theory, the proper term depends on the specific operation:

## **Type Conversion** (general term)
The umbrella term for changing between types.

## **Coercion**
Implicit, automatic conversion that the type system performs (e.g., `int` → `float` in C).

## **Cast**
Explicit conversion requested by the programmer (what you call "typecasting").

## **Subtyping / Subsumption**
When a value of subtype $A <: B$ is used where type $B$ is expected. This is the type-theoretic foundation for many "casts."

## **Refinement / Ascription**
Annotating a term with a more specific type: $e : T$ means "term $e$ has type $T$."

## **Injection / Embedding**
Mapping from one type into another (often for sum types or tagged unions).

## **Projection / Elimination**
Extracting a component from a product type or pattern-matching on a sum type.

## **Transmutation / Reinterpretation**
Unsafe bit-level reinterpretation (like C's `reinterpret_cast` or Rust's `transmute`).

For GerdooIDL's Zetha Algebra context, you'd likely use **coercion** for implicit conversions and **cast** or **conversion function** for explicit ones. If you're modeling target-specific behavior, **injection/projection** might be more precise for algebraic operations.

What kind of type conversion are you modeling in GerdooIDL?