CXX ?= c++
CPPFLAGS += -Iinclude -I../../firestone -I../../cornerstone/Henpeck -I../../headstone/SMTLIB2/include
CXXFLAGS ?= -O2
STRICT = -std=c++17 -Wall -Wextra -Wpedantic -Werror
BUILD ?= build
HEADERS = $(wildcard include/press/*.hpp)
.PHONY: all check clean
all: $(BUILD)/press-algebra
$(BUILD):
	mkdir -p "$@"
$(BUILD)/press-algebra: src/main.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(STRICT) $< -o $@
$(BUILD)/test-%: tests/%.cpp $(HEADERS) | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(STRICT) $< -o $@
check: all $(BUILD)/test-core $(BUILD)/test-flow $(BUILD)/test-math $(BUILD)/test-theories
	$(BUILD)/test-core
	$(BUILD)/test-flow
	$(BUILD)/test-math
	$(BUILD)/test-theories theories/PressGeometry.hen theories/PressSequences.hdt
	python3 tests/cli.py $(BUILD)/press-algebra .
clean:
	rm -rf "$(BUILD)"
