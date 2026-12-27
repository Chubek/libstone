# Verified implementation

Base 03200ff86af43acbb4ec7f1374e4f49204eab7cb.
Final local e7d6d0504cbeeb289a249cf343edb75dff6f1ec0.

Linux x86-64, GCC 14.2, CMake 3.31.6, C++20 and C11.

- Full standalone EDIR configuration: 10/10 CTests passed.
- Lean shared-library core with adapters and verification disabled:
  7/7 CTests passed.
- Six reference profiles and 22 wire goldens passed, including independent
  GNU as/objcopy validation of the x86-64 subset.
- Codec regression includes 14,000 randomized LEB128 round trips, signed
  and unsigned boundaries, split fields, scale/overflow, priority,
  alias handling, opaque records, symbolic fixups, truncated inputs and
  exact lookahead.
- Model/codec/serialization/verification direct ASan+UBSan checks passed
  (leak detection disabled because of executor ptrace restrictions).
- ArchML: all 23 shipped architecture sources validated; 754 concrete
  codec forms under the default conservative policy. Ten overlapping
  forms retained explicitly unavailable. With explicit source-order
  compatibility, 764 codec and 23 metadata forms; 760 successful actual
  independent encoding comparisons and exact round trips.
- SimpleISA: all 23 architecture sources validated; 2,863 concrete codec
  forms with independent byte round trips; 427 explicitly unavailable
  and 107 metadata-only.
- Actual LLSynth-generated RISC-V DSymspec catalog: 1,740 imported
  forward-only recipes retained as external, zero invented decoders.
- Independent verification smoke across all six reference profiles:
  1,191 sampled round trips without counterexample; all 55 tested pairwise
  disjointness claims verified. Sampled universal claims remain Unknown.
- Installed SDK: independent C11 and C++20 consumer builds and runs passed;
  installed verification CLI and adapter CLI exercised.
- All seven Git patches replayed serially with git am; aggregate diff
  applied after git apply --check. Resulting bytes and file modes of all 57
  changed files match final tested tree exactly.
- Final git diff --check and clean status. No push.
- Entire Libstone/Novostone aggregate, non-host execution environments,
  full ISA conformance and a future GED runtime were not tested.

This archive includes the actual integrated build/test logs, replay log,
adapter admission/round-trip counts, and installed-consumer log.
