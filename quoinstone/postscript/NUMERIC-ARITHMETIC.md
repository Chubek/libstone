# Arithmetic numeric contract

The arithmetic modules use CCAMR's signed 64-bit integer subtype and
IEEE binary64 real subtype. Integer bounds are `math.mininteger` and
`math.maxinteger`. Real results are rounded by CCAMR's host arithmetic;
subnormals and underflow to zero follow that arithmetic. A non-finite result
is `undefinedresult`, with the operand stack unchanged. Operands are expected
to be finite PostScript numbers; the current reader does not yet enforce that
invariant or implement PostScript numeric-token syntax.

For `add`, `sub`, and `mul`, two integers produce an integer when the exact
mathematical result fits; otherwise they produce a real. Mixed operands produce
a real. `abs` and `neg` preserve the subtype except that the smallest integer
promotes to a real. `div` always produces a real; zero divisors and non-finite
results produce `undefinedresult`. `idiv` and `mod` require integers, truncate
toward zero, and reject a zero divisor. `idiv` rejects the unrepresentable
smallest-integer / -1 quotient; `mod` returns zero for that pair.

Rounding operators preserve subtype; `round` breaks ties toward the greater
integer. All these operators validate stack depth before types, validate before
mutation, and do not touch the execution, dictionary, or graphics stacks. They
do not grow the operand stack. These are Level 1 numeric operators.

Adobe PostScript Language Reference, third edition, sections 3.2 and 3.3 and
Appendix B permit implementation-dependent numerical limits; section 8 operator
entries specify the individual type, promotion, rounding and error behavior.
Section 3.2 specifies promotion of out-of-range integer literals to real; the
current CCAMR `tonumber`-based reader is not a conforming implementation of
that token contract. Section 8's `undefinedresult` entry allows numeric overflow
or underflow; this implementation chooses binary64 gradual underflow.

Other numeric modules are independent and have not been adapted to enforce
finite inputs/results or this policy. In particular, math modules may produce
or propagate non-finite numbers differently, and the scanner can admit forms
or values outside PostScript syntax. These limitations prevent a whole-VM
conformance claim; they should be addressed in the reader and shared numeric
services, not by changing unrelated operators here.
