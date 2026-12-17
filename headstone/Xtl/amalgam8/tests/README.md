# Standalone Amalgam8 checks

From the repository root:

```sh
cmake -S cornerstone/Amalgam8 -B /tmp/opencode/xtl-am8 -DAMALGAM8_BUILD_TOOLS=ON
cmake --build /tmp/opencode/xtl-am8 --target amalgam8
python3 headstone/Xtl/amalgam8/tests/test_amalgam8.py /tmp/opencode/xtl-am8/amalgam8
```

Requires Python 3, a C11 compiler and a C++11 compiler (`CC` and `CXX` can
select them). Tests generate an Xtl API adapter, compile and run it with a
stubbed `Xtl_Eval`, and amalgamate the actual `xtl.h` public header and compile
detached C and C++ consumers. Both outputs are checked for repeatability.
The tests also check that the currently unsupported guarded include cycle in
`tcl.h` is diagnosed without overwriting an existing output. Temporary output
is removed automatically.

These are independent Amalgam8 CLI and public-header checks, not tests of
Xtl's integration, interpreter, linking, Tcl compatibility, or a full Xtl
source amalgamation. The adapter's quoted C body is trusted source, not
validated by Amalgam8; the C/C++ compilers validate it against `xtl.h`.
