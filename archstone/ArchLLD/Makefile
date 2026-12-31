PREFIX ?= /usr/local
BUILD ?= build
CMAKE ?= cmake
EXTENS1BL ?= ON
all:
	$(CMAKE) -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=Release -DARCHLLD_WITH_EXTENS1BL=$(EXTENS1BL) -DCMAKE_INSTALL_PREFIX=$(PREFIX)
	$(CMAKE) --build $(BUILD) --parallel 2
check: all
	cd $(BUILD) && ctest --output-on-failure
install: all
	$(CMAKE) --install $(BUILD)
clean:
	$(CMAKE) -E rm -rf $(BUILD)
.PHONY: all check install clean
