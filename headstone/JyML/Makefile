.POSIX:
AM8 = ../../cornerstone/Amalgam8
CXX = c++
PYTHON = python3

all: build/jymlc

build/amalgam8: scripts/generate.cpp $(AM8)/*.hpp ../../firestone/libdsl/LibDSL.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -std=c++20 -I$(AM8) -I../../firestone/libdsl scripts/generate.cpp -o $@

build/MarkupEntities.am8: scripts/generate_entities.py
	mkdir -p build
	$(PYTHON) scripts/generate_entities.py > $@.tmp
	mv $@.tmp $@

build/Compiler.hpp: src/*.am8 build/amalgam8 build/MarkupEntities.am8
	cp src/*.am8 build/
	build/amalgam8 --api build/Compiler.am8

build/parser: src/host.cpp build/Compiler.hpp
	$(CXX) $(CXXFLAGS) -std=c++20 -Ibuild src/host.cpp -o $@

build/jymlc: scripts/jymlc.py build/parser
	printf '%s\n' '#!/bin/sh' 'exec $(PYTHON) "$$(dirname "$$0")/../scripts/jymlc.py" "$$@"' > $@
	chmod +x $@

check: check-6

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

clean:
	rm -rf build
