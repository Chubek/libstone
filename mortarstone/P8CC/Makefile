.POSIX:
BUILD = build
CMAKE = cmake
CTEST = ctest
CMAKE_ARGS =

all:
	$(CMAKE) -S . -B "$(BUILD)" $(CMAKE_ARGS)
	$(CMAKE) --build "$(BUILD)"
check: all
	$(CTEST) --test-dir "$(BUILD)" --output-on-failure
clean:
	@if test -f "$(BUILD)/CMakeCache.txt"; then $(CMAKE) --build "$(BUILD)" --target clean; fi
