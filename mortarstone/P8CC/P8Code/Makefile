.POSIX:
CXX = c++
CC = cc
AR = ar
CXXFLAGS = -O2 -Wall -Wextra -Wpedantic
CFLAGS = -O2 -Wall -Wextra -Wpedantic
CPPFLAGS = -Iinclude -I../../../cornerstone/Dynamo/host/include
BUILD = build
HDRS = include/p8code/model.hpp include/p8code/isa.hpp include/p8code/verify.hpp include/p8code/numeric.hpp include/p8code/vm.hpp include/p8code/object.hpp include/p8code/assembly.hpp include/p8code/lift.hpp include/p8code/optimize.hpp include/p8code/p8code.hpp include/p8code/p8code.h include/p8code/literals.hpp

all: $(BUILD)/p8code $(BUILD)/libp8code.a
$(BUILD)/capi.o: src/capi.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -c src/capi.cpp -o $@
$(BUILD)/libp8code.a: $(BUILD)/capi.o
	$(AR) rcs $@ $(BUILD)/capi.o
$(BUILD)/p8code: src/main.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 src/main.cpp -o $@
$(BUILD)/test: tests/test.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 tests/test.cpp -o $@
$(BUILD)/c_test.o: tests/c_test.c include/p8code/p8code.h include/p8code/literals.hpp
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -c tests/c_test.c -o $@
$(BUILD)/c_test: $(BUILD)/c_test.o $(BUILD)/libp8code.a
	$(CXX) $(CXXFLAGS) $(BUILD)/c_test.o $(BUILD)/libp8code.a -o $@
$(BUILD)/advanced: tests/advanced.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 tests/advanced.cpp -o $@
check: all $(BUILD)/test $(BUILD)/c_test $(BUILD)/advanced
	$(BUILD)/test
	$(BUILD)/c_test
	$(BUILD)/advanced examples
	$(BUILD)/p8code assemble examples/arithmetic.p8a $(BUILD)/arithmetic.p8
	$(BUILD)/p8code verify $(BUILD)/arithmetic.p8
	test "$$($(BUILD)/p8code run $(BUILD)/arithmetic.p8)" = 42
	$(BUILD)/p8code optimize $(BUILD)/arithmetic.p8 $(BUILD)/optimized.p8
	test "$$($(BUILD)/p8code run $(BUILD)/optimized.p8)" = 42
	$(BUILD)/p8code disassemble $(BUILD)/arithmetic.p8 > $(BUILD)/roundtrip.p8a
	$(BUILD)/p8code assemble $(BUILD)/roundtrip.p8a $(BUILD)/roundtrip.p8
	cmp $(BUILD)/arithmetic.p8 $(BUILD)/roundtrip.p8
clean:
	rm -rf $(BUILD)
