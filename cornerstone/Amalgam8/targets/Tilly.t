{
  "id": "Tilly",
  "schema": 1,
  "display": "Tilly Domainlet (ahead-of-time C kernel bridge)",
  "paradigm": "Kernel",
  "extension": ".tly",
  "kind": "native-bridge",
  "semantic_profiles": ["kernel-aot"],
  "native_pipeline": {
    "id": "kernel-aot",
    "source_standard": ["c89", "c99", "c11"],
    "interface_format": "stdin-bytes-stdout-u32-v1",
    "runtime_form": "Domainlet"
  },
  "notes": [
    "kernel.ti defines the C source profile and the versioned process interface. This target is catalog metadata for the kernel precompiler; the AMIR template renderer cannot use it.",
    "The precompiler bundles a supported C header-only kernel and compiles its reviewed wrapper into a native executable before execution. The .tly extension identifies the Domainlet source, which invokes that prebuilt helper through the dedicated runner.",
    "The pilot exposes Millstone Adler-32 through an explicit Lua binding. Adding a kernel requires an explicit wrapper and binding; C symbols and types are not mapped automatically.",
    "The runner supplies execution policy and process isolation. Use trusted kernel source and wrappers; selecting this target grants no runtime capabilities.",
    "See commissary/tilly/DOMAINLETS.md for the pilot build and run commands."
  ]
}
