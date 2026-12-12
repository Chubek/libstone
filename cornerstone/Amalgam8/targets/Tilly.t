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
    "This descriptor records the retired ahead-of-time Domainlet pilot. The Tilly runtime no longer implements it.",
    "Kernel.ti defines the C source profile and versioned process interface recorded by this target. The AMIR template renderer cannot use it."
  ]
}
