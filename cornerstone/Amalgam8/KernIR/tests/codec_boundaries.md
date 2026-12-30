# Standalone codec boundary test

From the repository root, with a C++20 compiler and C compiler:

```sh
mkdir -p /tmp/opencode/kernir-codec-test
cc -std=c11 -Imillstone/kernels -c cornerstone/Amalgam8/KernIR/src/hash.c -o /tmp/opencode/kernir-codec-test/hash.o
c++ -std=c++20 -Icornerstone/Amalgam8/KernIR/include -Ithird_party/openaipp/third_party/nlohmann-json/single_include -Imillstone/kernels cornerstone/Amalgam8/KernIR/tests/codec_boundaries.cpp cornerstone/Amalgam8/KernIR/src/model.cpp cornerstone/Amalgam8/KernIR/src/codec.cpp /tmp/opencode/kernir-codec-test/hash.o -o /tmp/opencode/kernir-codec-test/test
/tmp/opencode/kernir-codec-test/test
```
