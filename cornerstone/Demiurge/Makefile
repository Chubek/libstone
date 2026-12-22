CXX = c++
CXXFLAGS = -std=c++20 -O0 -g0
FIRE = ../../firestone

all: build/engine

build/engine: src/engine.cpp $(FIRE)/libdsl/LibDSL.hpp $(FIRE)/libsynth/ComponentSynth.hpp $(FIRE)/libsynth/SequenceSynth.hpp $(FIRE)/libsynth/BottomUpEnumeration.hpp $(FIRE)/libsynth/common.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(FIRE) src/engine.cpp -o $@

test: all
	python3 tests/test.py

clean:
	rm -rf build
.PHONY: all test clean
