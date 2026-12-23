CXX = c++
CXXFLAGS = -std=c++20 -O0 -g0
FIRE = ../../firestone

all: build/engine build/libdemiurge.so build/sygus build/demirun build/smtcheck

build/engine: src/engine.cpp $(FIRE)/libdsl/LibDSL.hpp $(FIRE)/libsynth/ComponentSynth.hpp $(FIRE)/libsynth/SequenceSynth.hpp $(FIRE)/libsynth/BottomUpEnumeration.hpp $(FIRE)/libsynth/common.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(FIRE) src/engine.cpp -o $@

test: all
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -ISDK tests/embed.c -Lbuild -ldemiurge -o build/embed
	LD_LIBRARY_PATH="$(CURDIR)/build:$$LD_LIBRARY_PATH" build/embed
	python3 tests/test.py
	python3 tests/sdk_test.py
	python3 tests/structured_test.py

clean:
	rm -rf build
.PHONY: all test clean

MLVM = ../../novostone/MLVM
CCAMR = ../../headstone/CCAMR/include

build/libdemiurge.so: src/bridge.cpp SDK/ldemiurge.h $(MLVM)/ir/ir.cpp $(MLVM)/ir/ir.h $(MLVM)/kernel.h $(MLVM)/ilkern/detail.hpp $(wildcard $(CCAMR)/ccamr/*.hpp)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I../../novostone -I$(CCAMR) -shared -fPIC src/bridge.cpp $(MLVM)/ir/ir.cpp -o $@ -pthread

SMTLIB2 = ../../headstone/SMTLIB2/include
SMT_HEADERS = $(wildcard $(SMTLIB2)/smtlib2/*.hpp)

build/sygus: src/sygus.cpp $(SMT_HEADERS)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(SMTLIB2) src/sygus.cpp -o $@

build/demirun: src/runner.c SDK/ldemiurge.h build/libdemiurge.so
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 src/runner.c -Lbuild -ldemiurge -Wl,-rpath,'$$ORIGIN' -o $@

build/smtcheck: src/smtcheck.cpp $(SMT_HEADERS)
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(SMTLIB2) src/smtcheck.cpp -o $@
