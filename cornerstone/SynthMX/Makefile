CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic

LIBSYNTH := ../../firestone/libsynth
SOURCES := src/main.cpp src/operations.cpp src/parser.cpp src/synthesis.cpp
HEADERS := src/model.hpp src/synthesis.hpp include/synthmx/runtime.hpp \
           $(LIBSYNTH)/HoleTypes.hpp $(LIBSYNTH)/common.hpp

.PHONY: all clean test

all: synthmx

synthmx: $(SOURCES) $(HEADERS)
	$(CXX) $(CPPFLAGS) -Iinclude -I$(LIBSYNTH) $(CXXFLAGS) -std=c++20 $(SOURCES) $(LDFLAGS) $(LDLIBS) -o $@

test: synthmx
	CXX="$(CXX)" sh tests/frontend.sh
	CXX="$(CXX)" sh tests/cli.sh
	CXX="$(CXX)" sh tests/effects.sh

clean:
	$(RM) synthmx
