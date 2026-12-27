# Optional C23 and integration providers

sh_new_core() (include shiba30_features.h) creates a language-neutral native
context with identity preparation, no parser, and no selected semantic model.
A client must explicitly select a parser; compilation cannot silently fall back
to C23. New profile translations use this constructor. Legacy sh_new() keeps
C23 defaults when the provider is available. sh_provider_abi_version() and
sh_has_capability(name) report the compiled provider interface and services
independently of the translation's semantic status.

The language-neutral registry contains no C23 services. core_registry() and
standard_registry() add C23 only if available. SHIBA30_ENABLE_C23=OFF excludes
the C23 parser, preprocessor and analyzers from the binary. The historical ABI
functions are retained and fail explicitly if invoked without a required
provider. The shared core still contains compatibility fact projections and
C-style token helpers for diagnostics. Source preparation and snapshot management
are implemented outside the C23 provider.

Enable or disable features at configuration, for example:

    cmake -S cornerstone/Shiba30 -B build/core-only \
          -DSHIBA30_ENABLE_C23=OFF -DSHIBA30_ENABLE_LUA=OFF \
          -DSHIBA30_ENABLE_TCL=OFF -DSHIBA30_ENABLE_NATIVE_PLUGINS=OFF \
          -DSHIBA30_ENABLE_EXTERNAL_PARSERS=OFF
    cmake --build build/core-only
    ctest --test-dir build/core-only --output-on-failure

Reduced builds retain the profile composition SDK, Pascal/Scheme reference
profiles, Tria, the ASDL structural adapter, and the native callback interface.
Lua and Tcl are separately selectable, and the native plugin loader is not
linked when disabled. External providers use POSIX process APIs only when
enabled. Stub APIs report unavailability; capability discovery should be used
before attempting registration. The shipped Python, TypeScript, Lua and
Standard ML profiles use the external process capability and are independent
of the embedded Lua scripting option. CMake consumers can require components:

    find_package(Shiba30 REQUIRED COMPONENTS core c23 lua)

Valid optional component names are c23, lua, tcl, native_plugins, and
external_parsers. The usual imported target names and C ABI remain unchanged.
The full regression suite requires all features. Reduced configurations run
the independent-language and capability contract smoke test.
