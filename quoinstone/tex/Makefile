.POSIX:
.SUFFIXES: .cpp .o
CC = cc
CFLAGS = -O2
CXX = c++
CXXFLAGS = -O2 -std=c++17
FREETYPE = ../../third_party/freetype
FT_CPPFLAGS = -I$(FREETYPE)/include -Isrc -DFT2_BUILD_LIBRARY \
              '-DFT_CONFIG_MODULES_H="freetype-modules.h"'
FT_OBJECTS = src/ftbase.o src/ftinit.o src/ftsystem.o src/ftdebug.o \
             src/type1.o src/psaux.o src/psnames.o
TYPECORE = ../../millstone/kernels/mulib-typecore.h
DVIFONT = ../../millstone/kernels/mulib-dvifont.h
OBJECTS = src/alignment.o src/arithmetic.o src/assignments.o src/breaks.o \
          src/commands.o src/control.o src/diagnostics.o src/dump.o \
          src/expansion.o src/extensions.o src/files.o src/fonts.o \
          src/formats.o src/hyphenation.o src/initialize.o src/lists.o \
          src/main.o src/math.o src/math_mode.o src/nodes.o \
          src/packing.o src/pages.o src/paragraphs.o src/postscript.o \
          src/primitives.o src/quantities.o src/runtime.o src/scanner.o \
          src/shipout.o src/shutdown.o src/state.o src/strings.o \
          src/symbols.o src/tokens.o src/typecore.o

all: tex82ps latex-compiler

latex-compiler: build-etex/compiler/latex.fmt

build-etex/compiler/latex.fmt: vendor/pdftex-77a4817.tar.xz \
                              vendor/latex-texlive-2025.tar.xz \
                              tools/build-etex.sh tools/etex-env.sh \
                              resources/etex/texmf.cnf
	+sh tools/build-etex.sh

tex82ps: $(OBJECTS) $(FT_OBJECTS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJECTS) $(FT_OBJECTS) $(LDLIBS)

$(OBJECTS): src/engine.hpp

src/postscript.o: src/postscript.cpp $(TYPECORE) $(DVIFONT)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(FREETYPE)/include -c $< -o $@

src/typecore.o: src/typecore.c $(TYPECORE) $(DVIFONT)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

src/ftbase.o: $(FREETYPE)/src/base/ftbase.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@
src/ftinit.o: $(FREETYPE)/src/base/ftinit.c src/freetype-modules.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@
src/ftsystem.o: $(FREETYPE)/src/base/ftsystem.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@
src/ftdebug.o: $(FREETYPE)/src/base/ftdebug.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@
src/type1.o: $(FREETYPE)/src/type1/type1.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@
src/psaux.o: $(FREETYPE)/src/psaux/psaux.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@
src/psnames.o: $(FREETYPE)/src/psnames/psnames.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(FT_CPPFLAGS) -c $< -o $@

.cpp.o:
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

check: tex82ps
	sh tests/check.sh

check-latex: tex82ps latex-compiler
	sh tests/check-latex.sh

clean:
	rm -f $(OBJECTS) $(FT_OBJECTS) tex82ps
	rm -rf build-etex


