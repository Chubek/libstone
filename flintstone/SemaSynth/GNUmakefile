YASS_ROOT ?= ../../cornerstone/YASS
OUT ?= build
PYTHON ?= python3

.PHONY: check check-ccamr check-trusted check-c99 synthesize native host
check: native
	$(PYTHON) check.py "$(YASS_ROOT)/build/yass-native" "$(OUT)" plain

check-ccamr: native
	$(PYTHON) check.py "$(YASS_ROOT)/build/yass-native" "$(OUT)" ccamr

check-trusted: host
	$(PYTHON) check.py "$(YASS_ROOT)/build/yass" "$(OUT)" trusted

synthesize: native
	@test -n "$(SPEC)" || { echo "Usage: make synthesize SPEC=path/to/spec.semsyn" >&2; exit 2; }
	$(PYTHON) semsyn.py "$(SPEC)" --yass "$(YASS_ROOT)/build/yass-native" --out "$(OUT)"

check-c99: native
	$(PYTHON) semsyn.py ../../archstone/ArchCC/C99MemorySemantics.semsyn --yass "$(YASS_ROOT)/build/yass-native" --out "$(OUT)"
	$(PYTHON) semsyn.py ../../archstone/ArchCC/C99TypeSemantics.semsyn --yass "$(YASS_ROOT)/build/yass-native" --out "$(OUT)"

native:
	$(MAKE) -C "$(YASS_ROOT)" native

host: native
	$(MAKE) -C "$(YASS_ROOT)" all
