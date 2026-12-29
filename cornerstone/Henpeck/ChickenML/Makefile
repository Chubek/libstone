CXX ?= c++
CPPFLAGS += -I../../../firestone
CXXFLAGS ?= -O2
WARN = -std=c++17 -Wall -Wextra -Wpedantic -Werror
PYTHON ?= python3
BUILD ?= build
SML_PARSER ?= ../../Shiba30/languages/standardml/parser.sh

.PHONY: all check clean
all: $(BUILD)/chicken-replay
$(BUILD):
	mkdir -p $@
$(BUILD)/chicken-replay: replay.cpp Replay.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARN) $< -o $@
$(BUILD)/test-replay: tests/replay.cpp Replay.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARN) $< -o $@
$(BUILD)/test-extension: tests/extension.cpp Extension.hpp Host.hpp Replay.hpp ../SDK/Plugin.hpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(WARN) $< -o $@
check: $(BUILD)/chicken-replay $(BUILD)/test-replay $(BUILD)/test-extension
	$(BUILD)/test-replay
	$(BUILD)/test-extension "$(CURDIR)/chickenml.py" "$(abspath $(SML_PARSER))" "$(CURDIR)/examples/tactics.sml" "$(CURDIR)/examples/filter.sml"
	$(PYTHON) tests/test_chickenml.py --parser "$(SML_PARSER)" --replay "$(BUILD)/chicken-replay" --fixture "$(BUILD)/test-replay"
clean:
	rm -rf $(BUILD)
