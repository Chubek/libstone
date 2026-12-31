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
	"$(BUILD)/pascal-p8" compile examples/arithmetic.p8pas "$(BUILD)/arithmetic.p8"
	"$(BUILD)/p8code/p8code" verify "$(BUILD)/arithmetic.p8"
	test "$$("$(BUILD)/p8code/p8code" run "$(BUILD)/arithmetic.p8")" = 42
	"$(BUILD)/pascal-p8" assembly examples/arithmetic.p8pas > "$(BUILD)/arithmetic.p8a"
	"$(BUILD)/p8code/p8code" assemble "$(BUILD)/arithmetic.p8a" "$(BUILD)/roundtrip.p8"
	cmp "$(BUILD)/arithmetic.p8" "$(BUILD)/roundtrip.p8"

clean:
	@if test -f "$(BUILD)/CMakeCache.txt"; then $(CMAKE) --build "$(BUILD)" --target clean; fi
