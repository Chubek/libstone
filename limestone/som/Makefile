.POSIX:
CC = cc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -Iinclude
LDLIBS = -lm

all: build/som build/libsom.a build/libsom.so build/embed
build/som.o: src/som.c include/som.h include/som_sdk.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -c src/som.c -o $@
build/libsom.a: build/som.o
	ar rcs $@ build/som.o
build/libsom.so: build/som.o
	$(CC) -shared -o $@ build/som.o $(LDLIBS)
build/som: src/main.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) src/main.c build/libsom.a $(LDLIBS) -o $@
build/embed: SDK/embed.c build/libsom.so
	$(CC) $(CPPFLAGS) $(CFLAGS) SDK/embed.c -Lbuild -lsom $(LDLIBS) -o $@
build/check: tests/check.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/check.c build/libsom.a $(LDLIBS) -o $@
check: all build/check
	./build/check
	test "$$(LD_LIBRARY_PATH=build ./build/embed)" = 42
	test "$$(./build/som examples/Fibonacci.som)" = 89
	test "$$(./build/som examples/Args.som -- hello)" = hello
clean:
	rm -rf build
