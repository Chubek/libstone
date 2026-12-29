# POSIX-oriented build wrapper; CMake is used for dependency discovery,
# optional native extensions, C11/C++17 installation and CTest.
CMAKE ?= cmake
CTEST ?= ctest
BUILD ?= build
JOBS ?= 2
OPTIONS ?=
.PHONY: all configure check install clean
all: configure
	$(CMAKE) --build "$(BUILD)" --parallel "$(JOBS)"
configure:
	$(CMAKE) -S . -B "$(BUILD)" $(OPTIONS)
check: all
	$(CTEST) --test-dir "$(BUILD)" --output-on-failure
install: all
	$(CMAKE) --install "$(BUILD)"
clean:
	$(CMAKE) --build "$(BUILD)" --target clean
