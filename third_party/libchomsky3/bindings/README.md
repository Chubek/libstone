# Python SWIG bindings

These bindings expose a small Python-only facade, not the entire C API.
`Parser(pattern)` owns its native parser; `matches(text)` returns a boolean
and `error_message()` returns the parser's latest message. Matching follows
the native parser's semantics, not Python's `re` semantics. Patterns, inputs
and Unicode names must be Python strings without embedded NULs. The module
also exposes `chomsky3_version`, `chomsky3_jit_available`,
`chomsky3_unicode_name` and `chomsky3_unicode_codepoint`.

## Build and test on Linux

From the repository root, with CMake, a C compiler, SWIG, and CPython
development headers installed, run:

```sh
build="$PWD/build/python-swig"
out="$build/python"

cmake -S . -B "$build" \
  -DBUILD_SHARED_LIBS=ON -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
  -DCHOMSKY3_ENABLE_JIT=ON -DCHOMSKY3_BUILD_REGEXPPC=OFF \
  -DCHOMSKY3_INSTALL=OFF
cmake --build "$build" --target chomsky3

sh bindings/generate-bidnings.sh "$out"
cc -shared -fPIC $(python3-config --includes) -Iinclude \
  "$out/Chomsky3_wrap.c" -L"$build" -Wl,-rpath,"$build" -lchomsky3 \
  -o "$out/_Chomsky3$(python3-config --extension-suffix)"
PYTHONPATH="$out" python3 bindings/test_swig_python.py -v
```

Use `python3-config` from the same Python installation as `python3`. The
extension finds the shared library in the build directory at import time.

The generator accepts `SWIG` to select the executable. For an unpacked SWIG
installation, also set `SWIG_LIB` to its support directory (the directory
containing `swig.swg`), for example:

```sh
SWIG=/path/to/swig/usr/bin/swig \
SWIG_LIB=/path/to/swig/usr/share/swig/4.5.1 \
  sh bindings/generate-bidnings.sh "$out"
```
