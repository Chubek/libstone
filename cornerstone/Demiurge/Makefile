CXX = c++
CXXFLAGS = -std=c++20 -O0 -g0
FIRE = ../../firestone

all: build/engine build/libdemiurge.so

build/engine: src/engine.cpp $(FIRE)/libdsl/LibDSL.hpp $(FIRE)/libsynth/ComponentSynth.hpp $(FIRE)/libsynth/SequenceSynth.hpp $(FIRE)/libsynth/BottomUpEnumeration.hpp $(FIRE)/libsynth/common.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(FIRE) src/engine.cpp -o $@

test: all
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -ISDK tests/embed.c -Lbuild -ldemiurge -o build/embed
	LD_LIBRARY_PATH="$(CURDIR)/build:$$LD_LIBRARY_PATH" build/embed
	python3 tests/test.py
	python3 tests/sdk_test.py

clean:
	rm -rf build
.PHONY: all test clean

MLVM = ../../novostone/MLVM
CCAMR = ../../headstone/CCAMR/include

build/libdemiurge.so: src/bridge.cpp SDK/ldemiurge.h $(MLVM)/ir/ir.cpp $(MLVM)/ir/ir.h
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I../../novostone -I$(CCAMR) -shared -fPIC src/bridge.cpp $(MLVM)/ir/ir.cpp -o $@ -pthread
