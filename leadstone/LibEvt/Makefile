CMAKE ?= cmake
CTEST ?= ctest
BUILD ?= build
PREFIX ?= /usr/local
CMAKEFLAGS ?= -DCMAKE_BUILD_TYPE=Release

all:
	$(CMAKE) -S . -B $(BUILD) $(CMAKEFLAGS)
	$(CMAKE) --build $(BUILD)

check: all
	$(CTEST) --test-dir $(BUILD) --output-on-failure

install: all
	$(CMAKE) --install $(BUILD) --prefix $(PREFIX)

clean:
	$(CMAKE) --build $(BUILD) --target clean

.PHONY: all check install clean
