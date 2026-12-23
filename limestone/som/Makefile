.POSIX:
CC = cc
CFLAGS = -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
CPPFLAGS = -Iinclude
LDLIBS = -lm
UTF8PROC = ../../third_party/utf8proc
UNICODE_CPPFLAGS = -I$(UTF8PROC) -DUTF8PROC_STATIC
VM_HEADERS = src/bigint.h src/ir_internal.h src/ir_vm_impl.h include/som.h include/som_sdk.h include/som_ir.h include/som_ir_vm.h $(UTF8PROC)/utf8proc.h

all: build/som build/libsom.a build/libsom.so build/embed
build/utf8proc.o: $(UTF8PROC)/utf8proc.c $(UTF8PROC)/utf8proc.h $(UTF8PROC)/utf8proc_data.c
	mkdir -p build
	$(CC) $(CPPFLAGS) $(UNICODE_CPPFLAGS) $(CFLAGS) -fPIC -fvisibility=hidden -c $(UTF8PROC)/utf8proc.c -o $@
build/som.o: src/som.c $(VM_HEADERS)
	mkdir -p build
	$(CC) $(CPPFLAGS) $(UNICODE_CPPFLAGS) $(CFLAGS) -fPIC -c src/som.c -o $@
build/ir.o: src/ir.c src/ir_internal.h include/som_ir.h include/som_ir_vm.h include/som_sdk.h include/som.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -c src/ir.c -o $@
build/libsom.a: build/som.o build/ir.o build/utf8proc.o
	ar rcs $@ build/som.o build/ir.o build/utf8proc.o
build/libsom.so: build/som.o build/ir.o build/utf8proc.o
	$(CC) -shared -o $@ build/som.o build/ir.o build/utf8proc.o $(LDLIBS)
build/som: src/main.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) src/main.c build/libsom.a $(LDLIBS) -o $@
build/embed: SDK/embed.c build/libsom.so
	$(CC) $(CPPFLAGS) $(CFLAGS) SDK/embed.c -Lbuild -lsom $(LDLIBS) -o $@
build/check: tests/check.c tests/syntax.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/check.c tests/syntax.c build/libsom.a $(LDLIBS) -o $@
build/ir-test: tests/ir.c ../../headstone/Lapis/include/lapis.h build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/ir.c build/libsom.a $(LDLIBS) -o $@
build/numeric-test: tests/numeric.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/numeric.c build/libsom.a $(LDLIBS) -o $@
build/object-test: tests/object.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/object.c build/libsom.a $(LDLIBS) -o $@
build/collections-test: tests/collections.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/collections.c build/libsom.a $(LDLIBS) -o $@
build/gc-test: tests/gc.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/gc.c build/libsom.a $(LDLIBS) -o $@
build/conformance: tests/conformance.c build/libsom.a
	$(CC) $(CPPFLAGS) $(CFLAGS) tests/conformance.c build/libsom.a $(LDLIBS) -o $@
check: all build/check build/ir-test build/numeric-test build/object-test build/collections-test build/gc-test build/conformance
	./build/ir-test
	./build/check
	./build/numeric-test
	./build/object-test
	./build/collections-test
	./build/gc-test
	./build/conformance tests/conformance
	sh tests/classpath.sh ./build/som
	test "$$(LD_LIBRARY_PATH=build ./build/embed)" = 42
	test "$$(./build/som examples/Fibonacci.som)" = 89
	test "$$(./build/som examples/Args.som -- hello)" = hello
clean:
	rm -rf build

CXX = c++
LIBDSL = $(firstword $(wildcard ../../third_party/libdsl ../../firestone/libdsl))
build/jit.o: src/jit.cpp include/som_jit.h include/som_ir.h $(LIBDSL)/LibDSL.hpp
	mkdir -p build
	$(CXX) $(CPPFLAGS) -std=c++20 -O1 -I$(LIBDSL) -DSOM_ISA_DIR='"$(abspath $(LIBDSL))/instr"' -c src/jit.cpp -o $@
build/tier.o: src/som.c $(VM_HEADERS) src/tier.h include/som_jit.h
	mkdir -p build
	$(CC) $(CPPFLAGS) $(UNICODE_CPPFLAGS) $(CFLAGS) -DSOM_JIT -c src/som.c -o $@
build/libsomjit.a: build/tier.o build/ir.o build/utf8proc.o build/jit.o
	ar rcs $@ build/tier.o build/ir.o build/utf8proc.o build/jit.o
build/som-jit: src/main.c build/libsomjit.a
	$(CC) $(CPPFLAGS) $(CFLAGS) -DSOM_JIT -c src/main.c -o build/main-jit.o
	$(CXX) build/main-jit.o build/libsomjit.a $(LDLIBS) -o $@
jit: build/som-jit
check-jit: jit tests/jit.c
	$(CC) $(CPPFLAGS) $(CFLAGS) -c tests/jit.c -o build/test-jit.o
	$(CXX) build/test-jit.o build/libsomjit.a $(LDLIBS) -o build/test-jit
	./build/test-jit
	test "$$(./build/som-jit examples/Fibonacci.som)" = 89
