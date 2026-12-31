.POSIX:
CXX = c++
CC = cc
AR = ar
CXXFLAGS = -O2 -Wall -Wextra -Wpedantic
CFLAGS = -O2 -Wall -Wextra -Wpedantic
CPPFLAGS = -Iinclude -I../P8Code/include -I../../../cornerstone/Dynamo/host/include
BUILD = build
HDRS = include/pascalp8/compiler.hpp include/pascalp8/pascalp8.h ../P8Code/include/p8code/model.hpp ../P8Code/include/p8code/isa.hpp ../P8Code/include/p8code/verify.hpp ../P8Code/include/p8code/numeric.hpp ../P8Code/include/p8code/vm.hpp ../P8Code/include/p8code/object.hpp ../P8Code/include/p8code/assembly.hpp ../P8Code/include/p8code/lift.hpp ../P8Code/include/p8code/p8code.hpp ../P8Code/include/p8code/p8code.h ../P8Code/include/p8code/literals.hpp
all: $(BUILD)/pascal-p8 $(BUILD)/libpascalp8.a
$(BUILD)/pascal-p8: src/main.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 src/main.cpp -o $@
$(BUILD)/capi.o: src/capi.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -c src/capi.cpp -o $@
$(BUILD)/libpascalp8.a: $(BUILD)/capi.o
	$(AR) rcs $@ $(BUILD)/capi.o
$(BUILD)/test: tests/compiler.cpp $(HDRS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 tests/compiler.cpp -o $@
$(BUILD)/c_test.o: tests/c_test.c include/pascalp8/pascalp8.h
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -c tests/c_test.c -o $@
$(BUILD)/c_test: $(BUILD)/c_test.o $(BUILD)/libpascalp8.a
	$(MAKE) -C ../P8Code all
	$(CXX) $(CXXFLAGS) $(BUILD)/c_test.o $(BUILD)/libpascalp8.a ../P8Code/build/libp8code.a -o $@
check: all $(BUILD)/test $(BUILD)/c_test
	$(BUILD)/test examples
	$(BUILD)/c_test
	$(BUILD)/pascal-p8 compile examples/arithmetic.p8pas $(BUILD)/arithmetic.p8
	../P8Code/build/p8code verify $(BUILD)/arithmetic.p8
	test "$$(../P8Code/build/p8code run $(BUILD)/arithmetic.p8)" = 42
	$(BUILD)/pascal-p8 assembly examples/arithmetic.p8pas > $(BUILD)/arithmetic.p8a
	../P8Code/build/p8code assemble $(BUILD)/arithmetic.p8a $(BUILD)/roundtrip.p8
	cmp $(BUILD)/arithmetic.p8 $(BUILD)/roundtrip.p8
clean:
	rm -rf $(BUILD)
