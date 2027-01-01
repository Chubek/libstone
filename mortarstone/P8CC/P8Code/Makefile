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
	"$(BUILD)/p8code" assemble examples/arithmetic.p8a "$(BUILD)/arithmetic.p8"
	"$(BUILD)/p8code" verify "$(BUILD)/arithmetic.p8"
	"$(BUILD)/p8code" disassemble "$(BUILD)/arithmetic.p8" > "$(BUILD)/roundtrip.p8a"
	"$(BUILD)/p8code" assemble "$(BUILD)/roundtrip.p8a" "$(BUILD)/roundtrip.p8"
	cmp "$(BUILD)/arithmetic.p8" "$(BUILD)/roundtrip.p8"

clean:
	@if test -f "$(BUILD)/CMakeCache.txt"; then $(CMAKE) --build "$(BUILD)" --target clean; fi
