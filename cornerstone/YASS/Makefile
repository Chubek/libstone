.POSIX:
CXX = c++
CC = cc
AR = ar
CXXFLAGS = -std=c++20 -O1 -Wall -Wextra
CFLAGS = -std=c11 -O2 -Wall -Wextra
STONE = ../..
INCLUDES = -Iinclude -I$(STONE)/cornerstone/Henpeck -I$(STONE)/firestone -I$(STONE)/firestone/libsynth -I$(STONE)/headstone/SMTLIB2/include -I$(STONE)/millstone/kernels
EX1_INCLUDE = $(STONE)/tourchstone/extens1bl/include
EX1_LIB = $(STONE)/tourchstone/extens1bl/build
all: build/yass
native: build/yass-native
build:
	mkdir -p build
build/millstone.o: src/millstone.c
	mkdir -p build
	$(CC) $(CFLAGS) $(INCLUDES) -c src/millstone.c -o $@
build/core.o: src/core.cpp include/yass/sdk.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) $(INCLUDES) -DYASS_HOME='"$(CURDIR)"' -c src/core.cpp -o $@
build/libyass.a: build/core.o build/millstone.o
	$(AR) rcs $@ build/core.o build/millstone.o
build/yass-native: src/native.cpp build/libyass.a
	$(CXX) $(CXXFLAGS) -Iinclude src/native.cpp build/libyass.a -pthread -o $@
build/yass: src/tilly_host.cpp build/libyass.a
	$(CXX) $(CXXFLAGS) -Iinclude -I$(EX1_INCLUDE) src/tilly_host.cpp build/libyass.a -L$(EX1_LIB) -Wl,-rpath,$(abspath $(EX1_LIB)) -lextens1bl -pthread -o $@
check-core: build/yass-native
	python3 tests/check.py build/yass-native
check: check-host check-kerncc
check-host: build/yass
	python3 tests/check.py build/yass
	python3 tests/check_host.py build/yass
check-kerncc: build/yass
	python3 tests/check_host.py build/yass --kerncc
clean:
	rm -rf build

# Use the actual project manager in Tilly (named Marble in the current tree).
# These targets deliberately require the installed/full Tilly CLI.
TILLY = ../../mortarstone/Tilly/build/tilly
marble-check:
	$(TILLY) marble check
marble-install:
	$(TILLY) marble install
marble-demo: build/yass
	test ! -e build/CLIUtilGen
	$(TILLY) marble run
	test -x build/CLIUtilGen/CLIUtilGen
