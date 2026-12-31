.POSIX:
AM8 = ../../cornerstone/Amalgam8
CXX = c++
PYTHON = python3
atomic = tmp="$@.$$$$"; trap 'rm -f "$$tmp"' 0; trap 'exit 1' 1 2 3 15;

all: build/jymlc build/jybuild

build/amalgam8: scripts/generate.cpp $(AM8)/*.hpp ../../firestone/libdsl/LibDSL.hpp
	mkdir -p build
	$(atomic) $(CXX) $(CXXFLAGS) -std=c++20 -I$(AM8) -I../../firestone/libdsl \
		scripts/generate.cpp -o "$$tmp" && mv "$$tmp" "$@"

build/MarkupEntities.am8: scripts/generate_entities.py
	mkdir -p build
	$(atomic) $(PYTHON) scripts/generate_entities.py > "$$tmp" && mv "$$tmp" "$@"

build/EventCatalog.am8: scripts/generate_events.py
	mkdir -p build
	$(atomic) $(PYTHON) scripts/generate_events.py > "$$tmp" && mv "$$tmp" "$@"

build/Compiler.hpp: src/*.am8 build/amalgam8 build/MarkupEntities.am8 build/EventCatalog.am8
	@trap 'rm -f "$$tmp"' 0; trap 'exit 1' 1 2 3 15; \
	for source in src/*.am8; do \
		destination="build/$${source##*/}"; tmp="$$destination.$$$$"; \
		cp "$$source" "$$tmp" && mv "$$tmp" "$$destination" || exit 1; \
	done
	build/amalgam8 --api build/Compiler.am8

build/parser: src/host.cpp build/Compiler.hpp
	$(atomic) $(CXX) $(CXXFLAGS) -std=c++20 -Ibuild src/host.cpp -o "$$tmp" && mv "$$tmp" "$@"

build/jymlc: scripts/jymlc.py build/parser
	$(atomic) printf '%s\n' '#!/bin/sh' 'exec $(PYTHON) "$$(dirname "$$0")/../scripts/jymlc.py" "$$@"' \
		> "$$tmp" && chmod +x "$$tmp" && mv "$$tmp" "$@"

build/jybuild: scripts/jybuild.py scripts/jymlc.py build/parser
	$(atomic) printf '%s\n' '#!/bin/sh' 'exec $(PYTHON) "$$(dirname "$$0")/../scripts/jybuild.py" "$$@"' \
		> "$$tmp" && chmod +x "$$tmp" && mv "$$tmp" "$@"

.PHONY: all check check-1 check-2 check-3 check-4 check-5 check-6 check-7 check-8 check-release clean

check: check-8 check-platform check-stdlib check-hatch

check-1: all
	sh tests/check.sh
	$(PYTHON) tests/check_frontend.py

check-2: check-1
	$(PYTHON) tests/check_core.py

check-3: check-2
	$(PYTHON) tests/check_data.py

check-4: check-3
	$(PYTHON) tests/check_backend.py

check-5: check-4
	$(PYTHON) tests/check_dom.py

check-6: check-5
	$(PYTHON) tests/check_queries.py

check-7: check-6
	$(PYTHON) tests/check_apps.py

check-8: check-7
	$(PYTHON) tests/check_cli.py
	$(PYTHON) tests/check_install.py
	$(PYTHON) tests/check_regressions.py
	$(PYTHON) tests/check_release_app.py

check-platform: all
	$(PYTHON) tests/check_platform.py

.PHONY: check-platform check-webgpu check-stdlib check-hatch

check-stdlib: all
	$(PYTHON) tests/check_stdlib.py
	node tests/portable_runtime.mjs

check-hatch: all
	$(PYTHON) tests/check_hatch.py

check-webgpu: all
	$(PYTHON) tests/check_webgpu.py

check-release:
	JYML_MAKE="$(MAKE)" $(PYTHON) tests/check_release.py

# Installation and distribution
PREFIX ?= /usr/local
DESTDIR ?=
SOURCE_ARCHIVE ?= build/jyml-source.tar.gz
RUNTIME_ARCHIVE ?= build/jyml-runtime.tar.gz

.PHONY: install uninstall dist dist-source dist-runtime

install: all
	$(PYTHON) scripts/package.py install --prefix "$(PREFIX)" --destdir "$(DESTDIR)"

uninstall:
	$(PYTHON) scripts/package.py uninstall --prefix "$(PREFIX)" --destdir "$(DESTDIR)"

dist: dist-source dist-runtime

dist-source:
	$(PYTHON) scripts/package.py dist-source --output "$(SOURCE_ARCHIVE)"

dist-runtime: all
	$(PYTHON) scripts/package.py dist-runtime --output "$(RUNTIME_ARCHIVE)"

clean:
	rm -rf build
