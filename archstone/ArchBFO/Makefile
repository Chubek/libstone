PREFIX ?= /usr/local
BUILD ?= build
CXX ?= c++
CC ?= cc
AR ?= ar
CXXFLAGS ?= -O2 -Wall -Wextra
CFLAGS ?= -O2 -Wall -Wextra
SIMDETTE ?= 1
SIMDETTE_INCLUDE ?= ../../leadstone/Simdette/include
CPPFLAGS += -Iinclude
ifeq ($(SIMDETTE),1)
CPPFLAGS += -I$(SIMDETTE_INCLUDE) -DARCHBFO_SIMDETTE
endif
CPPFLAGS += -DARCHBFO_FORMAT_DIR='"$(PREFIX)/share/archbfo/formats"'
HEADERS := $(wildcard include/archbfo/*)
all: $(BUILD)/archbfo $(BUILD)/libarchbfo.a $(BUILD)/libarchbfo.so
$(BUILD):
	mkdir -p $@
$(BUILD)/abi.o: src/abi.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC -c $< -o $@
$(BUILD)/libarchbfo.a: $(BUILD)/abi.o
	$(AR) rcs $@ $<
$(BUILD)/libarchbfo.so: $(BUILD)/abi.o
	$(CXX) -shared $(LDFLAGS) $< -o $@
$(BUILD)/archbfo: tools/archbfo.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(LDFLAGS) $< -o $@
$(BUILD)/test: tests/test.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(LDFLAGS) $< -o $@
$(BUILD)/abi-test.o: tests/abi.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -c $< -o $@
$(BUILD)/abi-test: $(BUILD)/abi-test.o $(BUILD)/libarchbfo.a
	$(CXX) $(LDFLAGS) $^ -o $@
check: all $(BUILD)/test $(BUILD)/abi-test
	sh tests/check.sh "$(abspath $(BUILD))" "$(CC)" "$(CXX)"
install: all
	mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/lib" "$(DESTDIR)$(PREFIX)/include/archbfo" "$(DESTDIR)$(PREFIX)/share/archbfo/formats"
	cp $(BUILD)/archbfo "$(DESTDIR)$(PREFIX)/bin/"
	cp $(BUILD)/libarchbfo.a $(BUILD)/libarchbfo.so "$(DESTDIR)$(PREFIX)/lib/"
	cp include/archbfo/* "$(DESTDIR)$(PREFIX)/include/archbfo/"
	cp formats/*.abfo "$(DESTDIR)$(PREFIX)/share/archbfo/formats/"
clean:
	rm -rf "$(BUILD)"
.PHONY: all check install clean
