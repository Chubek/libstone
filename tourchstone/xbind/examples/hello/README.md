# hello XBind fixture

This fixture pairs a small C library with one `.xbind` spec. It exercises
integer, floating-point, and borrowed string bindings.

Run these commands from `tourchstone/xbind`:

```sh
xbind --find-spec hello examples/hello
xbind --dump-spec hello examples/hello
xbind --capabilities
xbind --emit-crystal hello examples/hello
xbind --emit-d hello examples/hello
xbind --emit-go hello examples/hello
xbind --emit-java hello examples/hello
xbind --emit-java-class hello examples/hello
xbind --emit-nodejs hello examples/hello
xbind --emit-ocaml-ml hello examples/hello
xbind --emit-pascal hello examples/hello
xbind --emit-rust hello examples/hello
xbind --emit-smlnj hello examples/hello
xbind --emit-tcl hello examples/hello
```

The code generation tests compile and run this fixture for each emitter when
its SDK is available.
See the [manual](../../MANUAL.md#ir-signature-checks-and-binding-generation)
for build commands.
