CXX = c++
CXXFLAGS = -O2 -std=c++20
CPPFLAGS = -I.
all: wetstone-cli
HEADERS = $(shell find . -name '*.hpp' -o -name '*.h')
wetstone-cli: cli/main.cpp $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) cli/main.cpp -o $@
check:
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/test_expansion.cpp sdk/ABI.cpp -o wetstone-expansion-test
	./wetstone-expansion-test
clean:
	rm -f wetstone-cli wetstone-expansion-test
