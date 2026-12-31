CXX = c++
CXXFLAGS = -O2 -std=c++20
CPPFLAGS = -I.
all: wetstone-cli
HEADERS = $(shell find . -name '*.hpp' -o -name '*.h')
wetstone-cli: cli/main.cpp $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) cli/main.cpp -o $@ -ldl
check:
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG tests/test_expansion.cpp sdk/ABI.cpp -o wetstone-expansion-test
	./wetstone-expansion-test
clean:
	rm -f wetstone-cli wetstone-expansion-test
	rm -rf .wetstone-test

CC = cc
check-advanced:
	mkdir -p .wetstone-test
	$(CC) -std=c11 -shared -fPIC tests/plugin_fixture.c -o .wetstone-test/plugin.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG tests/test_advanced.cpp -lgmpxx -lgmp -ldl -pthread -o .wetstone-test/advanced
	rm -rf .wetstone-test/cache
	./.wetstone-test/advanced ./.wetstone-test/plugin.so ./.wetstone-test/cache
check-henpeck:
	mkdir -p .wetstone-test
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG -I../firestone -I../headstone/SMTLIB2/include -DWETSTONE_TEST_POLY_PROOF tests/test_henpeck.cpp -lgmpxx -lgmp -o .wetstone-test/henpeck
	./.wetstone-test/henpeck
JSON_INCLUDE = ../third_party/libshell/third_party/taskflow/3rd-party
check-adapters:
	mkdir -p .wetstone-test
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG -I.. -I../firestone -I../cornerstone/Shiba30/include -I../cornerstone/Shiba30/sdk/include -I../cornerstone/Dynamo/host/include -I../cornerstone/Amalgam8/KernIR/include -I../novostone/SequentIR/include -I$(JSON_INCLUDE) tests/test_adapters.cpp ../cornerstone/Amalgam8/KernIR/src/model.cpp -o .wetstone-test/adapters
	./.wetstone-test/adapters

CORE_TESTS = core cfg domains interprocedural symbolic pointer soundness typed semantic_ir
ALIAS_TESTS = alias_foundations alias_algorithms
ALIAS_SRC = alias-analysis/TypeDAG.cpp alias-analysis/MemoryLocation.cpp alias-analysis/CallSite.cpp alias-analysis/MustMay.cpp alias-analysis/DependenceTypes.cpp alias-analysis/LoopDependenceAnalysis.cpp alias-analysis/DirectAnalysis.cpp alias-analysis/RegionBasedAnalysis.cpp
check-core:
	mkdir -p .wetstone-test
	set -e; for t in $(CORE_TESTS); do $(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG tests/test_$$t.cpp -o .wetstone-test/$$t; ./.wetstone-test/$$t; done
	set -e; for t in $(ALIAS_TESTS); do $(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG tests/test_$$t.cpp $(ALIAS_SRC) -o .wetstone-test/$$t; ./.wetstone-test/$$t; done

check-all: check check-core check-advanced check-henpeck check-adapters check-c11

.PHONY: all clean check check-core check-all check-advanced check-henpeck check-adapters

check-c11:
	mkdir -p .wetstone-test
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG tests/test_c11.cpp -o .wetstone-test/c11
	./.wetstone-test/c11

.PHONY: check-c11

check-semantic-ir:
	mkdir -p .wetstone-test
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -UNDEBUG tests/test_semantic_ir.cpp -o .wetstone-test/semantic_ir
	./.wetstone-test/semantic_ir

.PHONY: check-semantic-ir
