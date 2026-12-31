# POSIX-oriented, out-of-tree Lazuli build. Override BUILD/CXX/CXXFLAGS as needed.
ROOT = ../..
BUILD = build
CXX = c++
CC = cc
CXXFLAGS = -O0 -g0
CFLAGS = -O2
PYTHON = python3
AM8_CPPFLAGS = -I$(ROOT)/cornerstone/Amalgam8 -I$(ROOT)/firestone/libdsl
RUBY_CPPFLAGS = -Iinclude -I$(ROOT)/firestone/libbignum
REPL_CPPFLAGS = $(RUBY_CPPFLAGS) -I$(ROOT)/cornerstone/Amalgam8/REPLGen/include -I$(ROOT)/leadstone/TTyPack/include -I$(ROOT)/leadstone/ZethaDB/include
CPP20 = -std=c++20
REPL_LIBS = -pthread -ldl
# Optional MLVM backend, see amalgam8/README.md. Supply library paths when
# using a separate build or installation.
MLVM_BUILD = $(BUILD)/mlvm
MLVM_LIBS = $(MLVM_BUILD)/libmlvm_ilkern.a $(MLVM_BUILD)/libmlvm_bekern.a \
	$(MLVM_BUILD)/extens1bl/libextens1bl.so
MLVM_RUNTIME_DIRS = $(sort $(dir $(filter %.so %.dylib,$(MLVM_LIBS))))
MLVM_LINK_FLAGS = $(foreach dir,$(MLVM_RUNTIME_DIRS),-Wl,-rpath,$(abspath $(dir)))
MLVM_CPPFLAGS = -DLAZULI_WITH_MLVM -I$(ROOT)/novostone
CMAKE = cmake

AM8 = $(BUILD)/lazuli-am8
CLI_CPP = $(BUILD)/generated/LazuliCLI.cpp
CLI = $(BUILD)/lazuli
ILAZULI_CPP = $(BUILD)/generated/ILazuli.cpp
ILAZULI = $(BUILD)/ilazuli
DIST = $(BUILD)/dist/Lazuli.hpp
HEADERS = $(wildcard include/lazuli/*.hpp)
SDK_HEADER = SDK/include/lazuli/sdk.hpp
SDK_EXAMPLE = SDK/examples/host_extension.cpp
COMPILER_HEADERS = $(wildcard $(ROOT)/cornerstone/Amalgam8/*.hpp) $(ROOT)/cornerstone/Amalgam8/REPLGen/Plugin.hpp
REPL_HEADERS = $(wildcard $(ROOT)/cornerstone/Amalgam8/REPLGen/include/replgen/*.hpp)
TEST_SOURCES = $(filter-out tests/native.cpp tests/repl.cpp,$(wildcard tests/*.cpp))
TEST_PROGRAMS = $(patsubst tests/%.cpp,$(BUILD)/tests/%, $(TEST_SOURCES))

.PHONY: all regen check-generated dist ilazuli native mlvm check check-c-abi check-cli check-ilazuli check-native check-repl check-cpp check-sdk check-standalone check-differential inventory
all: $(CLI) $(DIST)
dist: $(DIST)

$(AM8): tools/amalgam8_lazuli.cpp amalgam8/Plugin.hpp $(COMPILER_HEADERS)
	mkdir -p $(BUILD)
	$(CXX) $(CPP20) $(CXXFLAGS) $(AM8_CPPFLAGS) tools/amalgam8_lazuli.cpp -o $@

# Check in the derived metadata for direct header-only consumers. Build-time
# regeneration is explicit; normal builds never silently mutate source files.
regen: $(AM8)
	$(AM8) api amalgam8/Metadata.am8 include/lazuli/generated.hpp
	$(AM8) api amalgam8/Runtime.am8 include/lazuli/generated_runtime.hpp

check-generated: $(AM8)
	mkdir -p $(BUILD)/generated
	$(AM8) api amalgam8/Metadata.am8 $(BUILD)/generated/metadata-check.hpp
	cmp include/lazuli/generated.hpp $(BUILD)/generated/metadata-check.hpp
	$(AM8) api amalgam8/Runtime.am8 $(BUILD)/generated/runtime-check.hpp
	cmp include/lazuli/generated_runtime.hpp $(BUILD)/generated/runtime-check.hpp
	$(AM8) amir amalgam8/Runtime.am8 $(BUILD)/generated/Runtime.amir.json
	$(AM8) amir amalgam8/Metadata.am8 $(BUILD)/generated/Metadata.amir.json
	$(PYTHON) tests/generator.py $(AM8)

$(CLI_CPP): $(AM8) amalgam8/LazuliCLI.am8
	mkdir -p $(BUILD)/generated
	$(AM8) cli amalgam8/LazuliCLI.am8 $@

$(CLI): $(CLI_CPP) $(HEADERS) $(REPL_HEADERS)
	$(CXX) $(CPP20) $(CXXFLAGS) $(REPL_CPPFLAGS) $(CLI_CPP) $(REPL_LIBS) -o $@

$(ILAZULI_CPP): $(AM8) repl/ILazuli.am8
	mkdir -p $(BUILD)/generated
	$(AM8) cli repl/ILazuli.am8 $@

$(ILAZULI): $(ILAZULI_CPP) repl/interactive.hpp $(HEADERS) $(REPL_HEADERS)
	$(CXX) $(CPP20) $(CXXFLAGS) $(REPL_CPPFLAGS) -Irepl $(ILAZULI_CPP) $(REPL_LIBS) -o $@

ilazuli: $(ILAZULI)

$(DIST): $(AM8) $(HEADERS) $(SDK_HEADER) $(ROOT)/firestone/libbignum/BigInt.hpp
	mkdir -p $(BUILD)/dist
	$(AM8) amalgamate $(SDK_HEADER) $@ include $(ROOT)/firestone/libbignum

$(BUILD)/lazuli-native: $(CLI_CPP) $(HEADERS) $(REPL_HEADERS) $(MLVM_LIBS)
	$(CXX) $(CPP20) $(CXXFLAGS) $(REPL_CPPFLAGS) $(MLVM_CPPFLAGS) $(CLI_CPP) $(MLVM_LIBS) $(MLVM_LINK_FLAGS) $(REPL_LIBS) -o $@

native: $(BUILD)/lazuli-native

# The opt-in MLVM build includes its scripting runtime in a known directory.
# Lazuli's VM, REPL, and standalone header do not use these libraries.
mlvm:
	$(CMAKE) -S $(ROOT)/novostone/MLVM -B $(MLVM_BUILD) -DBUILD_TESTING=OFF \
		-DMLVM_WITH_ISL=OFF -DMLVM_WITH_SANDSTONE=OFF -DMLVM_BUILD_CLI=OFF \
		-DCMAKE_DISABLE_FIND_PACKAGE_Extens1bl=TRUE
	$(CMAKE) --build $(MLVM_BUILD) --target mlvm_ilkern mlvm_bekern

$(BUILD)/tests/%: tests/%.cpp $(HEADERS)
	mkdir -p $(BUILD)/tests
	$(CXX) $(CPP20) $(CXXFLAGS) $(RUBY_CPPFLAGS) $< -o $@

$(BUILD)/tests/repl: tests/repl.cpp $(HEADERS) $(REPL_HEADERS)
	mkdir -p $(BUILD)/tests
	$(CXX) $(CPP20) $(CXXFLAGS) $(REPL_CPPFLAGS) tests/repl.cpp $(REPL_LIBS) -o $@

$(BUILD)/tests/c_embed.o: tests/c_embed.c include/lazuli/lazuli_c.h
	mkdir -p $(BUILD)/tests
	$(CC) -std=c11 $(CFLAGS) -Iinclude -c tests/c_embed.c -o $@

$(BUILD)/tests/c_embed_bridge.o: tests/c_embed_bridge.cxx $(HEADERS)
	mkdir -p $(BUILD)/tests
	$(CXX) $(CPP20) $(CXXFLAGS) $(RUBY_CPPFLAGS) -c tests/c_embed_bridge.cxx -o $@

$(BUILD)/tests/c_embed: $(BUILD)/tests/c_embed.o $(BUILD)/tests/c_embed_bridge.o
	$(CXX) $(BUILD)/tests/c_embed.o $(BUILD)/tests/c_embed_bridge.o -o $@

check-c-abi: $(BUILD)/tests/c_embed
	$(BUILD)/tests/c_embed

check-cpp: $(TEST_PROGRAMS)
	@set -e; for program in $(TEST_PROGRAMS); do echo "run $$program"; "$$program"; done

$(BUILD)/tests/sdk: $(SDK_EXAMPLE) $(SDK_HEADER) $(HEADERS)
	mkdir -p $(BUILD)/tests
	$(CXX) $(CPP20) $(CXXFLAGS) $(RUBY_CPPFLAGS) -ISDK/include $< -o $@

$(BUILD)/tests/sdk-amalgamated: $(SDK_EXAMPLE) $(DIST)
	mkdir -p $(BUILD)/tests
	$(CXX) $(CPP20) $(CXXFLAGS) -DLAZULI_SDK_AMALGAMATED -I$(dir $(DIST)) $< -o $@

check-sdk: $(BUILD)/tests/sdk $(BUILD)/tests/sdk-amalgamated
	$(BUILD)/tests/sdk
	$(BUILD)/tests/sdk-amalgamated

check-repl: $(BUILD)/tests/repl
	$(BUILD)/tests/repl

check-cli: $(CLI)
	$(PYTHON) tests/cli.py $(CLI)
	$(PYTHON) tests/repl_pty.py $(CLI)

check-ilazuli: $(ILAZULI)
	$(PYTHON) tests/ilazuli.py $(ILAZULI)
	$(PYTHON) tests/repl_pty.py $(ILAZULI) --ilazuli

check-standalone: $(DIST)
	$(PYTHON) tests/standalone.py $(DIST) "$(CXX)"

$(BUILD)/tests/native: tests/native.cpp $(HEADERS) $(MLVM_LIBS)
	mkdir -p $(BUILD)/tests
	$(CXX) $(CPP20) $(CXXFLAGS) $(RUBY_CPPFLAGS) $(MLVM_CPPFLAGS) tests/native.cpp $(MLVM_LIBS) $(MLVM_LINK_FLAGS) -o $@

check-native: $(BUILD)/lazuli-native $(BUILD)/tests/native
	sh tests/native_object.sh $(BUILD)/tests/native
	$(PYTHON) tests/cli.py $(BUILD)/lazuli-native --native

check-differential: $(CLI)
	$(PYTHON) tests/differential.py $(CLI)

check: check-generated check-cpp check-c-abi check-repl check-cli check-sdk check-standalone check-differential

inventory:
	$(PYTHON) tools/reference_inventory.py --root $(ROOT)
