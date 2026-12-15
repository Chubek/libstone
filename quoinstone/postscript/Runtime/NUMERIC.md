# Numeric token service

`numeric.lua` returns `parse` and `install`. `parse(text)` takes one complete
regular token and returns its integer or real value, `nil, "notnumber"` for a
name, or `nil, "limitcheck"` for an out-of-range numeric token. It implements
PostScript Language Reference, third edition, section 3.2, using this VM's
signed 64-bit integer and binary64 real model. Radix integers use unsigned
64-bit two's-complement bit patterns. Decimal integers outside the signed range
promote to real; real overflow and unsigned radix overflow are `limitcheck`.
Binary64 underflow follows CCAMR's number conversion.

`install(vm, scan)` supplies `vm.numeric_parse` and `vm.numeric_operand`.
The latter handles numeric operands and readable composite strings, scanning
only the first token as required by the section 8 `cvi` and `cvr` entries.
An empty string gives `syntaxerror`; a nonnumeric token gives `typecheck`;
malformed nonnumeric objects are diagnosed by `vm.read_object`. This differs
from the guide's claim that all malformed numeric-looking strings produce
`syntaxerror`: section 8 specifies token-equivalent scanning, and a regular
token such as `12x` is a name (section 3.2).

The driver installs this service for `cvi` and `cvr`. It does **not** yet
replace `tonumber` in `Runtime/execution.lua` or `Runtime/vm.lua`: the owner of
the reader must integrate `vm.numeric_parse` there, handling `notnumber` as a
name and propagating `limitcheck`. Until then standalone source numeric tokens
and numbers read from string operands can differ.
