BUILD ?= build
PREFIX ?= /usr/local
CMAKE ?= cmake
CMAKE_FLAGS ?= -DCMAKE_BUILD_TYPE=Release
all:
	$(CMAKE) -S . -B $(BUILD) $(CMAKE_FLAGS)
	$(CMAKE) --build $(BUILD)
check: all
	ctest --test-dir $(BUILD) --output-on-failure
install: all
	$(CMAKE) --install $(BUILD) --prefix $(PREFIX)
clean:
	$(CMAKE) -E rm -rf $(BUILD)
.PHONY: all check install clean
