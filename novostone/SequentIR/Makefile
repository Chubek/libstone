BUILD_DIR ?= build
CMAKE ?= cmake
CTEST ?= ctest

.PHONY: all test
all:
	$(CMAKE) -S . -B "$(BUILD_DIR)"
	$(CMAKE) --build "$(BUILD_DIR)"

test: all
	$(CTEST) --test-dir "$(BUILD_DIR)" --output-on-failure
