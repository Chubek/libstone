# Xtl has a CMake build; use the same dependency graph for both entry points.
CMAKE ?= cmake
CTEST ?= ctest
BUILD ?= build
CMAKE_FLAGS ?=
JOBS ?= 2
PREFIX ?= /usr/local
all:
	$(CMAKE) -S . -B $(BUILD) $(CMAKE_FLAGS)
	$(CMAKE) --build $(BUILD) --parallel $(JOBS)
check: all
	$(CTEST) --test-dir $(BUILD) --output-on-failure
install: all
	$(CMAKE) --install $(BUILD) --prefix $(PREFIX)
clean:
	$(CMAKE) -E rm -rf $(BUILD)
.PHONY: all check install clean
