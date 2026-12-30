# Standalone semantic CFG verifier test

From the repository root with a C++20 compiler and nlohmann-json headers:

```sh
c++ -std=c++20 -Wall -Wextra -Werror \
  -Icornerstone/Amalgam8/KernIR/include \
  -Ithird_party/openaipp/third_party/nlohmann-json/include \
  cornerstone/Amalgam8/KernIR/src/model.cpp \
  cornerstone/Amalgam8/KernIR/tests/semantic_cfg.cpp \
  -o /tmp/opencode/semantic-cfg-test
/tmp/opencode/semantic-cfg-test
```

This exercises accepted branching and cyclic CFGs, plus malformed-IR rejection.
The existing `codec_boundaries.md` test independently checks KernIR/1 replay.
