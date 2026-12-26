.POSIX:
CC = cc
CXX = c++
AR = ar
CFLAGS = -O2 -std=c11 -Wall -Wextra
CXXFLAGS = -O2 -std=c++20 -Wall -Wextra -Wpedantic
CPPFLAGS = -Iinclude -I../../millstone/kernels -I../../firestone
LDFLAGS =
LDLIBS = -pthread
BUILD = build
PREFIX = /usr/local
OBJ = $(BUILD)/hash.o $(BUILD)/store.o $(BUILD)/manifest.o $(BUILD)/runner.o $(BUILD)/reference.o
HEADERS = include/capsule/capsule.hpp include/capsule/reference.hpp
all: $(BUILD)/capsule
$(BUILD)/hash.o: src/hash.c ../../millstone/kernels/mulib-sha.h ../../millstone/kernels/detail/mulib-hash-core.h
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c src/hash.c -o $@
$(BUILD)/store.o: src/store.cpp $(HEADERS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c src/store.cpp -o $@
$(BUILD)/manifest.o: src/manifest.cpp $(HEADERS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c src/manifest.cpp -o $@
$(BUILD)/runner.o: src/runner.cpp $(HEADERS)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c src/runner.cpp -o $@
$(BUILD)/reference.o: src/reference.cpp $(HEADERS) ../../firestone/libir/Typed3AC.hpp ../../firestone/libir/Untyped3AC.hpp ../../firestone/libir/Common.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c src/reference.cpp -o $@
$(BUILD)/libcapsule.a: $(OBJ)
	$(AR) rcs $@ $(OBJ)
$(BUILD)/capsule: tools/main.cpp $(BUILD)/libcapsule.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) tools/main.cpp $(BUILD)/libcapsule.a $(LDLIBS) -o $@
$(BUILD)/capsule-test: tests/test.cpp $(BUILD)/libcapsule.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) tests/test.cpp $(BUILD)/libcapsule.a $(LDLIBS) -o $@
$(BUILD)/capsule-store-codec-test: tests/store_codec.cpp $(BUILD)/libcapsule.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) tests/store_codec.cpp $(BUILD)/libcapsule.a $(LDLIBS) -o $@
$(BUILD)/capsule-runner-test: tests/runner.cpp $(BUILD)/libcapsule.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) tests/runner.cpp $(BUILD)/libcapsule.a $(LDLIBS) -o $@
check: $(BUILD)/capsule $(BUILD)/capsule-test $(BUILD)/capsule-store-codec-test $(BUILD)/capsule-runner-test
	$(BUILD)/capsule-test
	$(BUILD)/capsule-store-codec-test
	$(BUILD)/capsule-runner-test
	python3 tests/cli.py $(BUILD)/capsule
	python3 tests/reference_offsets.py $(BUILD)/capsule
install: all
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include/capsule
	install -m 755 $(BUILD)/capsule $(DESTDIR)$(PREFIX)/bin/capsule
	install -m 644 $(BUILD)/libcapsule.a $(DESTDIR)$(PREFIX)/lib/libcapsule.a
	install -m 644 $(HEADERS) $(DESTDIR)$(PREFIX)/include/capsule/
clean:
	rm -rf $(BUILD)
