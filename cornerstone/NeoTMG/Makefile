.POSIX:
CCAMR = ../../headstone/CCAMR
LIBDSL = ../../firestone/libdsl
PERL = perl
CXX = c++
CXXFLAGS = -O1

test:
	$(PERL) -S prove -l t

codegen:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(LIBDSL)" bridges/codegen.cpp $(LDFLAGS) -o build/neo-codegen

mull:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(LIBDSL)" bridges/mull.cpp $(LDFLAGS) -o build/neo-mull

native:
	mkdir -p build lib/auto/NeoTMG/Native
	$(PERL) -MExtUtils::ParseXS -e 'ExtUtils::ParseXS::process_file(filename => $$ARGV[0], output => $$ARGV[1], prototypes => 0)' bridges/native.xs build/neotmg-native.c
	`$(PERL) -MConfig -e 'print $$Config{cc}'` \
		`$(PERL) -MConfig -e 'print "@Config{qw(ccflags cccdlflags lddlflags)}"'` \
		-I"`$(PERL) -MConfig -e 'print $$Config{archlibexp}'`/CORE" -ISDK \
		$(CPPFLAGS) $(CFLAGS) build/neotmg-native.c $(LDFLAGS) -ldl \
		-o lib/auto/NeoTMG/Native/Native.`$(PERL) -MConfig -e 'print $$Config{dlext}'`

ccamr:
	$(CXX) $(CXXFLAGS) -std=c++17 -I$(CCAMR)/include bridges/ccamr.cpp -o bin/neo-ccamr

clean:
	rm -f bin/neo-ccamr build/neo-codegen build/neo-mull build/neo-mlvm build/neo-codegen-firestone build/neo-diagnostics build/mlvm/*.o build/mlvm/mlvm_syntax_grammar.hpp build/neotmg-native.c \
		lib/auto/NeoTMG/Native/Native.`$(PERL) -MConfig -e 'print $$Config{dlext}'`

MLVM = ../../novostone/MLVM
TRIA = ../../cornerstone/Tria
CC = cc
mlvm:
	mkdir -p build/mlvm
	$(PERL) -e 'local $$/; $$g=<>; print "#pragma once\nnamespace mlvm::syntax { inline constexpr char grammar_source[] = R\"mlvm_tria(\n",$$g,")mlvm_tria\"; }\n"' "$(MLVM)/syntax/mlvm.tria" > build/mlvm/mlvm_syntax_grammar.hpp
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -I"$(TRIA)" -c "$(TRIA)/tria.c" -o build/mlvm/tria.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(MLVM)/.." -I"$(TRIA)" -Ibuild/mlvm -c "$(MLVM)/syntax/module.cpp" -o build/mlvm/syntax.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(MLVM)/.." -c "$(MLVM)/dialect/registry.cpp" -o build/mlvm/dialect.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(LIBDSL)" -c "$(MLVM)/backend/mull/pipeline.cpp" -o build/mlvm/pipeline.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(MLVM)/.." -c "$(MLVM)/backend/mull/scalar.cpp" -o build/mlvm/scalar.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(MLVM)/.." -I"$(LIBDSL)" bridges/mlvm.cpp build/mlvm/tria.o build/mlvm/syntax.o build/mlvm/dialect.o build/mlvm/pipeline.o build/mlvm/scalar.o $(LDFLAGS) -o build/neo-mlvm

check: native codegen mull ccamr mlvm diagnostics codegen-firestone
	PERL="$(PERL)" sh scripts/check-all.sh

FIRESTONE = ../../firestone
codegen-firestone:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -DNEOTMG_FIRESTONE_NATIVE -I"$(FIRESTONE)" -I"$(LIBDSL)" bridges/codegen.cpp $(LDFLAGS) -o build/neo-codegen-firestone

diagnostics:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I"$(FIRESTONE)" bridges/diagnostics.cpp $(LDFLAGS) -o build/neo-diagnostics
