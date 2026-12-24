.POSIX:
CC = cc
CXX = c++
AR = ar
CFLAGS = -O2 -std=c11
CXXFLAGS = -O2 -std=c++20 -Wall -Wextra
CPPFLAGS = -Iinclude -Ipostscript/include -I../firestone -I../millstone/kernels
LDFLAGS =
LDLIBS = -ldl
BUILD = build
CCAMR = -DQUOINSTONE_ENABLE_CCAMR=1 -I../headstone/CCAMR/include
XTL = -DQUOINSTONE_ENABLE_XTL=1 -I../headstone/Xtl/include
XTL_LIBRARY = $(BUILD)/xtl/libxtl.a
FREETYPE = ../third_party/freetype
HARFBUZZ = ../third_party/harfbuzz
UTF8PROC = ../third_party/utf8proc
FRIBIDI = $(BUILD)/fribidi/fribidi.o
TYPOGRAPHY_CPPFLAGS = -isystem $(HARFBUZZ)/src -isystem $(UTF8PROC) -isystem $(BUILD)/fribidi/include
FT_SOURCES = base/ftbase base/ftinit base/ftsystem base/ftdebug type1/type1 psaux/psaux psnames/psnames
FT_OBJECTS = $(addprefix $(BUILD)/ft/,$(addsuffix .o,$(FT_SOURCES)))
ETEX_BINARY = $(BUILD)/libexec/quointex/pdftex

OBJECTS = $(BUILD)/token_machine.o $(BUILD)/compiler.o $(BUILD)/etex.o $(BUILD)/script_job.o $(BUILD)/layout.o $(BUILD)/render.o $(BUILD)/math.o $(BUILD)/kernels.o $(BUILD)/tex_c.o $(BUILD)/dvi.o $(BUILD)/dvi-metrics.o $(FT_OBJECTS) $(BUILD)/typography.o $(BUILD)/harfbuzz.o $(BUILD)/utf8proc.o $(FRIBIDI)

all: $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/domtex $(BUILD)/domlatex $(BUILD)/quoinps

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/token_machine.o: document/token_machine.cpp document/token_machine.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/token_machine.cpp -o $@

$(BUILD)/compiler.o: document/compiler.cpp document/token_machine.hpp document/etex.hpp document/script_job.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/compiler.cpp -o $@

$(ETEX_BINARY): scripts/build-etex.sh vendor/pdftex-77a4817.tar.xz
	sh scripts/build-etex.sh "$(CURDIR)/vendor/pdftex-77a4817.tar.xz" "$(abspath $@)" "$(MAKE)" 2

$(BUILD)/etex.o: document/etex.cpp document/etex.hpp document/script_job.hpp include/quoinstone/document.hpp postscript/include/postscript/dvi.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) \
	    -DQUOINSTONE_ETEX_BUILD='"$(abspath $(ETEX_BINARY))"' \
	    -DQUOINSTONE_ETEX_INSTALL='"/usr/local/libexec/quointex/pdftex"' \
	    -DQUOINSTONE_ETEX_RELATIVE='"../libexec/quointex/pdftex"' -c document/etex.cpp -o $@

$(BUILD)/script_job.o: document/script_job.cpp document/script_job.hpp include/quoinstone/script_context.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/script_job.cpp -o $@

$(BUILD)/dvi.o: postscript/dvi/driver.cpp postscript/include/postscript/dvi.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I$(FREETYPE)/include \
	    -DQUOINSTONE_TEXLIB_SOURCE='"$(CURDIR)/texlib"' \
	    -DQUOINSTONE_TEXLIB_INSTALL='"/usr/local/share/quoinstone/texlib"' \
	    -DQUOINSTONE_TEXLIB_RELATIVE='"../share/quoinstone/texlib"' -c postscript/dvi/driver.cpp -o $@

$(BUILD)/dvi-metrics.o: postscript/dvi/metrics.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c postscript/dvi/metrics.c -o $@

$(FT_OBJECTS): $(BUILD)/ft/%.o: $(FREETYPE)/src/%.c postscript/dvi/freetype-modules.h
	mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -I$(FREETYPE)/include -Ipostscript/dvi -DFT2_BUILD_LIBRARY \
	    '-DFT_CONFIG_MODULES_H="freetype-modules.h"' -c $< -o $@

$(FRIBIDI): scripts/build-fribidi.sh vendor/fribidi-1.0.16.tar.xz
	sh scripts/build-fribidi.sh "$(CURDIR)/vendor/fribidi-1.0.16.tar.xz" "$(abspath $@)" "$(MAKE)" "$(CC)"

$(BUILD)/harfbuzz.o: $(HARFBUZZ)/src/harfbuzz.cc
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) -std=c++17 -O1 -fPIC -c $(HARFBUZZ)/src/harfbuzz.cc -o $@

$(BUILD)/utf8proc.o: $(UTF8PROC)/utf8proc.c $(UTF8PROC)/utf8proc.h $(UTF8PROC)/utf8proc_data.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(UTF8PROC)/utf8proc.c -o $@

$(BUILD)/typography.o: document/typography.cpp document/typography.hpp $(FRIBIDI)
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) -c document/typography.cpp -o $@

$(BUILD)/layout.o: document/layout.cpp document/typography.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp layout/smt_line_break.h ../headstone/SMTLIB2/include/smtlib2/lia_solver.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) -c document/layout.cpp -o $@

$(BUILD)/render.o: document/render.cpp document/typography.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) -c document/render.cpp -o $@

$(BUILD)/kernels.o: document/kernels.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c document/kernels.c -o $@

$(BUILD)/tex_c.o: sdk/tex_c.cpp include/quoinstone/tex_c.h include/quoinstone/tex.hpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c sdk/tex_c.cpp -o $@

$(BUILD)/libquoinstone.a: $(OBJECTS)
	$(AR) rcs $@ $(OBJECTS)

$(BUILD)/math.o: document/math.cpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/math.cpp -o $@

$(BUILD)/ps-math.o: postscript/src/math.cpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c postscript/src/math.cpp -o $@

$(BUILD)/libquoinpsmath.a: $(BUILD)/ps-math.o
	$(AR) rcs $@ $(BUILD)/ps-math.o

$(BUILD)/latex-format.o: latex/format.cpp include/quoinstone/latex.hpp include/quoinstone/tex.hpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c latex/format.cpp -o $@

$(BUILD)/libquoinlatex.a: $(BUILD)/latex-format.o
	$(AR) rcs $@ $(BUILD)/latex-format.o

$(BUILD)/cli.o: document/main.cpp include/quoinstone/document.hpp include/quoinstone/trusted_scripts.hpp integrations/ccamr_document.hpp integrations/xtl_document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CCAMR) $(XTL) $(CXXFLAGS) -c document/main.cpp -o $@

$(XTL_LIBRARY): ../headstone/Xtl/CMakeLists.txt
	cmake -S ../headstone/Xtl -B "$(BUILD)/xtl" -DBUILD_TESTING=OFF \
	    -DXTL_USE_TTYPACK=OFF -DXTL_USE_ISOCLINE=OFF -DXTL_USE_MEMTKX=OFF \
	    -DXTL_USE_JIT=OFF -DXTL_USE_BASELINE_JIT=OFF -DXTL_USE_FFI=OFF
	cmake --build "$(BUILD)/xtl" --target xtl -j2

$(BUILD)/quointex: document/tex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(ETEX_BINARY) $(XTL_LIBRARY)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(XTL_LIBRARY) $(LDLIBS) -pthread -o $@

$(BUILD)/quoinlatex: document/latex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(XTL_LIBRARY)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/latex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(XTL_LIBRARY) $(LDLIBS) -pthread -o $@

$(BUILD)/quoinps: postscript/tools/mathml.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) postscript/tools/mathml.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/domtex: $(BUILD)/quointex
	cp $(BUILD)/quointex $@

$(BUILD)/domlatex: $(BUILD)/quoinlatex
	cp $(BUILD)/quoinlatex $@

$(BUILD)/document-test: document/tests/document_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/document_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

test: $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/quoinps $(BUILD)/document-test
	$(BUILD)/document-test
	python3 document/tests/formats.py $(BUILD)/quoinlatex $(BUILD)/quointex $(BUILD)/quoinps
	python3 document/tests/etex.py $(BUILD)/quointex $(BUILD)/quoinps $(ETEX_BINARY)
	python3 document/tests/scripts.py $(BUILD)/quointex $(BUILD)/quoinlatex

clean:
	rm -rf $(BUILD)
