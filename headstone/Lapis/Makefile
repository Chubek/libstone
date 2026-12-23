.POSIX:
CC = cc
CXX = c++
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -Iinclude
LDLIBS = -lm

all: build/lapis
build:
	mkdir -p build
build/lapis: cli/lapis.c include/lapis.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) cli/lapis.c $(LDLIBS) -o $@
build/test-lapis: tests/test_lapis.c include/lapis.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/test_lapis.c $(LDLIBS) -o $@
build/implementation.o: tests/implementation.c include/lapis.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c tests/implementation.c -o $@
build/consumer: tests/consumer.cpp build/implementation.o include/lapis.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) tests/consumer.cpp build/implementation.o $(LDLIBS) -o $@
check: build/test-lapis build/consumer build/lapis
	./build/test-lapis
	./build/consumer
	sh tests/cli.sh ./build/lapis
clean:
	rm -rf build

build/fuzz-parser: tests/fuzz_parser.c include/lapis.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/fuzz_parser.c $(LDLIBS) -o $@
check-fuzz: build/fuzz-parser
	./build/fuzz-parser

SOM = ../../limestone/som
check-som: build
	sh sync-ir.sh --check
	$(MAKE) -C $(SOM) build/libsom.a
	$(CC) $(CPPFLAGS) -I$(SOM)/include $(CFLAGS) examples/som.c $(SOM)/build/libsom.a $(LDLIBS) -o build/som-example
	./build/som-example
