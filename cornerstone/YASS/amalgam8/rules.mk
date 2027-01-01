AMALGAM8 ?= $(STONE)/build/amalgam8/amalgam8
YASS_PHASE_SOURCE = amalgam8/JobPhases.am8
YASS_PHASE_HEADER = amalgam8/JobPhases.hpp

INCLUDES += -Iamalgam8
build/core.o: $(YASS_PHASE_HEADER)

.PHONY: regenerate-amalgam8 check-amalgam8
regenerate-amalgam8:
	"$(AMALGAM8)" --api "$(YASS_PHASE_SOURCE)"

check-amalgam8:
	@set -eu; \
	tmp=$$(mktemp -d); \
	trap 'rm -rf "$$tmp"' EXIT; \
	cp "$(YASS_PHASE_SOURCE)" "$$tmp/"; \
	"$(AMALGAM8)" --api "$$tmp/JobPhases.am8"; \
	diff -u "$(YASS_PHASE_HEADER)" "$$tmp/JobPhases.hpp"
