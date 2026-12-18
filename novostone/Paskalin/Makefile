.POSIX:
CXX = c++
CXXFLAGS = -O2 -g0 -Wall -Wextra
CPPFLAGS = -Iinclude
LDLIBS = -lgmpxx -lgmp -pthread
PREFIX = /usr/local
OBJ = src/capi.o src/parser.o src/verify.o src/value.o src/tensor.o src/runtime.o src/io.o src/cli.o
all: pask libpaskalin.a
libpaskalin.a: $(OBJ)
	ar rcs $@ $(OBJ)
pask: src/main.o libpaskalin.a
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ src/main.o libpaskalin.a $(LDLIBS)
$(OBJ) src/main.o: include/paskalin.h include/paskalin.hpp src/internal.hpp
.SUFFIXES: .cpp .o
.cpp.o:
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -pthread -c $< -o $@
test: all
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 tests/api.cpp libpaskalin.a $(LDLIBS) -o tests/api
	./tests/api
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 tests/numeric.cpp libpaskalin.a $(LDLIBS) -o tests/numeric
	./tests/numeric
	cc -Iinclude -std=c99 -Wall -Wextra -c tests/embed.c -o tests/embed.o
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o tests/embed tests/embed.o libpaskalin.a $(LDLIBS)
	./tests/embed
	sh tests/check.sh
install: all
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include
	cp pask $(DESTDIR)$(PREFIX)/bin/
	cp libpaskalin.a $(DESTDIR)$(PREFIX)/lib/
	cp include/paskalin.h include/paskalin.hpp $(DESTDIR)$(PREFIX)/include/
clean:
	rm -f tests/embed tests/embed.o src/*.o libpaskalin.a pask tests/api tests/numeric
