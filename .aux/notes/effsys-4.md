An effect system in programming language theory is a formal method for tracking and controlling computational effects (like I/O, state mutation, exceptions, non-determinism) at the type level. The core idea is to make effects explicit in the type system, allowing the compiler and programmer to reason about what side effects a computation might perform.

## What Effect Systems Track

Effect systems distinguish between pure computations (which always produce the same output for the same input with no side effects) and effectful computations. They track effects like:
- Memory mutation
- I/O operations
- Exceptions
- Non-determinism
- Control flow alterations

## How Different Approaches Achieve Safety

**Monads** achieve safety through encapsulation and sequencing. They wrap effectful computations in a type constructor (like `IO a` in Haskell) and provide controlled ways to compose effects through `bind` operations. The type system prevents you from accidentally mixing pure and effectful code, and the monad laws ensure predictable composition.

**Algebraic effect handlers** provide more flexibility by separating effect declaration from handling. You can declare what effects a computation uses (like `State` or `Except`) and then provide handlers that interpret these effects in different ways. This modularity allows the same effectful code to be interpreted differently in different contexts.

**Linear type systems** achieve safety by tracking resource usage, ensuring resources are used exactly once. This prevents use-after-free errors and resource leaks.

**Capability-based systems** control effects by requiring explicit permission tokens, ensuring effects only occur where authorized.

## Mathematical Foundations

These systems draw heavily from several mathematical disciplines:

**Category Theory** provides the foundational framework. Monads are category-theoretic structures, and the monad laws come directly from category theory. Functors, natural transformations, and adjunctions all play roles in understanding how effects compose and transform.

**Type Theory** gives us the tools to express effects in types. Dependent types, linear types, and effect types all extend basic type systems to capture more precise information about computation behavior.

**Domain Theory** helps model the semantics of effectful computations, particularly when dealing with non-termination and recursive effects.

**Logic** connects through the Curry-Howard correspondence, where effect systems often correspond to particular logical systems. For instance, linear logic corresponds to linear type systems.

**Algebra** appears in algebraic effects, where effects are modeled as operations in algebraic theories, and handlers correspond to algebra homomorphisms.

The safety these systems provide comes from making implicit computational behavior explicit in types, allowing both human reasoning and mechanical verification of effect usage. This prevents common classes of errors like unhandled exceptions, resource leaks, or unexpected side effects, while still allowing expressive programming with effects when needed.