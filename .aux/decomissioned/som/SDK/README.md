# C extension SDK

Compile embed.c from the component root with the static library.

```sh
make
cc -std=c11 -Iinclude SDK/embed.c build/libsom.a -lm -o build/host
./build/host
```

The example creates a Host class with a class-side primitive and sends
twice: with the argument 21. The result is 42.

1. Check som_abi_version() against SOM_ABI_VERSION before registration.
2. Load classes with som_load. A primitive declaration is optional.
3. Build a som_binding array with the target class, class-side flag,
   exact selector, argument count, C function and opaque context.
4. Call som_install once per table. All entries are checked before
   publication. Duplicate entries, unknown classes, incompatible primitive
   declarations and replacement of implemented methods are rejected.
5. The callback receives borrowed receiver and argument handles. Construct
   return values in the same VM. Use som_fail for diagnostics. A NULL
   return fails the current send. som_field and som_set_field access
   declared fields. Native code must check argument types and arithmetic.

Names are copied during registration. Keep callbacks and their context
alive through VM destruction. Do not retain the argument vector, reenter
execution, install methods or destroy the VM from callbacks. A writer
returns nonzero on success and receives a byte count. Both writer and
primitive callbacks run synchronously on the calling thread.
