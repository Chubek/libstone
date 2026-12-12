.POSIX:
AM8 = ../../cornerstone/Amalgam8
CXX = c++
PYTHON = python3

all: build/jymlc

build/amalgam8: $(AM8)/Amalgam8Base.cpp $(AM8)/*.hpp ../../firestone/libdsl/LibDSL.hpp
	mkdir -p build
	$(CXX) $(CXXFLAGS) -std=c++20 -I../../firestone/libdsl $(AM8)/Amalgam8Base.cpp -o $@

build/Lexer.am8: src/Lexer.am8 build/amalgam8
	cp src/Lexer.am8 build/

build/Parser.hpp: src/Parser.am8 build/Lexer.am8 build/amalgam8
	cp src/Parser.am8 build/
	build/amalgam8 --api build/Parser.am8

build/parser: src/host.cpp build/Parser.hpp
	$(CXX) $(CXXFLAGS) -std=c++20 -Ibuild src/host.cpp -o $@

build/jymlc: scripts/jymlc.py build/parser
	printf '%s\n' '#!/bin/sh' 'exec $(PYTHON) "$$(dirname "$$0")/../scripts/jymlc.py" "$$@"' > $@
	chmod +x $@

check: check-1

check-1: all
	sh tests/check.sh
	$(PYTHON) tests/check_frontend.py

clean:
	rm -rf build
