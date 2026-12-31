.POSIX:
CC = cc
CXX = c++
AR = ar
CFLAGS = -O2 -std=c11
CXXFLAGS = -O2 -std=c++20 -Wall -Wextra
CPPFLAGS = -Iinclude -Ipostscript/include -I../firestone -I../millstone/kernels
LDFLAGS =
LDLIBS = -ldl
# Optional ICU: make ICU_CPPFLAGS="-DQUOINSTONE_HAS_ICU=1 $(shell pkg-config --cflags icu-i18n)" ICU_LIBS="$(shell pkg-config --libs icu-i18n)"
ICU_CPPFLAGS =
ICU_LIBS =
LDLIBS += $(ICU_LIBS)
BUILD = build
PRESS_CERTIFICATES ?= 0
PRESS_PROOF_CPPFLAGS = -DQUOINSTONE_PRESS_CERTIFICATES=1 -I../cornerstone/Henpeck -I../headstone/SMTLIB2/include
ifeq ($(PRESS_CERTIFICATES),1)
PRESS_CPPFLAGS = $(PRESS_PROOF_CPPFLAGS)
PRESS_TOOL = $(BUILD)/quoinverify
PRESS_TEST = $(BUILD)/press-evidence-test
endif
EXTENS1BL = -DQUOINSTONE_ENABLE_EXTENS1BL=1 -I../tourchstone/extens1bl/include
EXTENS1BL_LIBRARY = $(BUILD)/extens1bl/libextens1bl.so
EXTENS1BL_LINK = -L$(BUILD)/extens1bl -lextens1bl -Wl,-rpath,'$$ORIGIN/extens1bl'
FREETYPE = ../third_party/freetype
HARFBUZZ = ../third_party/harfbuzz
UTF8PROC = ../third_party/utf8proc
SHEENBIDI = ../third_party/sheenbidi
TYPOGRAPHY_CPPFLAGS = $(ICU_CPPFLAGS) -isystem $(HARFBUZZ)/src -isystem $(UTF8PROC) -isystem $(SHEENBIDI)/Headers
FT_SOURCES = base/ftbase base/ftinit base/ftsystem base/ftdebug type1/type1 psaux/psaux psnames/psnames
FT_OBJECTS = $(addprefix $(BUILD)/ft/,$(addsuffix .o,$(FT_SOURCES)))
OBJECTS = $(BUILD)/token_machine.o $(BUILD)/compiler.o $(BUILD)/script_job.o $(BUILD)/functions.o $(BUILD)/records.o $(BUILD)/layout.o $(BUILD)/render.o $(BUILD)/svg.o $(BUILD)/math.o $(BUILD)/math_font.o $(BUILD)/math_typeset.o $(BUILD)/kernels.o $(BUILD)/tex_c.o $(BUILD)/dvi.o $(BUILD)/dvi-metrics.o $(FT_OBJECTS) $(BUILD)/typography.o $(BUILD)/hyphenation.o $(BUILD)/manifest.o $(BUILD)/consolidation.o $(BUILD)/package_loader.o $(BUILD)/crossref.o $(BUILD)/index.o $(BUILD)/harfbuzz.o $(BUILD)/utf8proc.o $(BUILD)/sheenbidi.o

all: $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/domtex $(BUILD)/domlatex $(BUILD)/quoinps $(PRESS_TOOL)

$(BUILD)/compiler.o $(BUILD)/layout.o $(BUILD)/render.o $(BUILD)/tex_c.o $(BUILD)/latex-format.o $(BUILD)/cli.o: include/quoinstone/graphics.hpp

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/token_machine.o: document/token_machine.cpp document/token_machine.hpp document/format_io.hpp document/utf8.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/token_machine.cpp -o $@

$(BUILD)/compiler.o: document/compiler.cpp include/quoinstone/orient.hpp document/token_machine.hpp document/format_io.hpp document/script_job.hpp document/functions.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp include/quoinstone/svg.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/compiler.cpp -o $@

$(BUILD)/svg.o: document/svg.cpp include/quoinstone/svg.hpp include/quoinstone/graphics.hpp ../third_party/nanosvg/src/nanosvg.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) -isystem ../third_party/nanosvg/src $(CXXFLAGS) -c document/svg.cpp -o $@

$(BUILD)/script_job.o: document/script_job.cpp document/script_job.hpp document/functions.hpp document/token_machine.hpp document/format_io.hpp document/string_literal.hpp include/quoinstone/script_context.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/script_job.cpp -o $@

$(BUILD)/functions.o: document/functions.cpp document/functions.hpp document/records.hpp document/format_io.hpp document/string_literal.hpp document/token_machine.hpp document/utf8.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/functions.cpp -o $@

$(BUILD)/records.o: document/records.cpp document/records.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/records.cpp -o $@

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

$(BUILD)/sheenbidi.o: $(shell find $(SHEENBIDI)/Source $(SHEENBIDI)/Headers -type f)
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -fPIC -DSB_CONFIG_UNITY \
	    -I$(SHEENBIDI)/Headers -I$(SHEENBIDI)/Source -c $(SHEENBIDI)/Source/SheenBidi.c -o $@

$(BUILD)/harfbuzz.o: $(HARFBUZZ)/src/harfbuzz.cc
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) -std=c++17 -O1 -fPIC -c $(HARFBUZZ)/src/harfbuzz.cc -o $@

$(BUILD)/utf8proc.o: $(UTF8PROC)/utf8proc.c $(UTF8PROC)/utf8proc.h $(UTF8PROC)/utf8proc_data.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(UTF8PROC)/utf8proc.c -o $@

$(BUILD)/hyphenation.o: core/hyphenation.cpp core/hyphenation.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c core/hyphenation.cpp -o $@

$(BUILD)/manifest.o: packages/manifest.cpp packages/manifest.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c packages/manifest.cpp -o $@

$(BUILD)/consolidation.o: document/consolidation.cpp document/consolidation.hpp extensions/crossref.h extensions/index.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/consolidation.cpp -o $@

$(BUILD)/package_loader.o: document/package_loader.cpp packages/manifest.hpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/package_loader.cpp -o $@

$(BUILD)/crossref.o: extensions/crossref.cpp extensions/crossref.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c extensions/crossref.cpp -o $@

$(BUILD)/index.o: extensions/index.cpp extensions/index.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c extensions/index.cpp -o $@

$(BUILD)/typography.o: document/typography.cpp document/typography.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) -c document/typography.cpp -o $@

$(BUILD)/layout.o: document/layout.cpp document/press_layout.hpp document/math_font_provider.hpp fonts/math_typeset.h fonts/math_font.h document/typography.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp layout/smt_line_break.h ../headstone/SMTLIB2/include/smtlib2/lia_solver.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(PRESS_CPPFLAGS) $(CXXFLAGS) -c document/layout.cpp -o $@

$(BUILD)/render.o: document/render.cpp document/typography.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) -c document/render.cpp -o $@

$(BUILD)/kernels.o: document/kernels.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c document/kernels.c -o $@

$(BUILD)/tex_c.o: sdk/tex_c.cpp include/quoinstone/tex_c.h include/quoinstone/tex.hpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c sdk/tex_c.cpp -o $@

$(BUILD)/libquoinstone.a: $(OBJECTS) Makefile
	tmp=$$(mktemp -d "$@.XXXXXX"); trap 'rm -f "$$tmp/archive"; rmdir "$$tmp"' EXIT; \
	    $(AR) rcs "$$tmp/archive" $(OBJECTS) && mv "$$tmp/archive" $@

$(BUILD)/math_font.o: fonts/math_font.cpp fonts/math_font.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c fonts/math_font.cpp -o $@

$(BUILD)/math_typeset.o: fonts/math_typeset.cpp fonts/math_typeset.h fonts/math_font.h postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c fonts/math_typeset.cpp -o $@

$(BUILD)/math.o: document/math.cpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/math.cpp -o $@

$(BUILD)/ps-math.o: postscript/src/math.cpp postscript/src/math_layout.hpp postscript/src/math_alphabet.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c postscript/src/math.cpp -o $@

$(BUILD)/libquoinpsmath.a: $(BUILD)/ps-math.o
	$(AR) rcs $@ $(BUILD)/ps-math.o

$(BUILD)/latex-format.o: latex/format.cpp include/quoinstone/latex.hpp include/quoinstone/tex.hpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c latex/format.cpp -o $@

$(BUILD)/libquoinlatex.a: $(BUILD)/latex-format.o
	$(AR) rcs $@ $(BUILD)/latex-format.o

$(BUILD)/cli.o: document/main.cpp include/quoinstone/document.hpp include/quoinstone/extens1bl_document.hpp include/quoinstone/extens1bl_scripts.hpp ../tourchstone/extens1bl/include/extens1bl.h
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(EXTENS1BL) $(CXXFLAGS) -c document/main.cpp -o $@

$(EXTENS1BL_LIBRARY): ../tourchstone/extens1bl/CMakeLists.txt $(wildcard ../tourchstone/extens1bl/src/*)
	cmake -S ../tourchstone/extens1bl -B "$(BUILD)/extens1bl" -DBUILD_TESTING=OFF -DEXTENS1BL_BUILD_TESTS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON
	cmake --build "$(BUILD)/extens1bl" --target extens1bl -j2

$(BUILD)/quointex: document/tex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(EXTENS1BL_LIBRARY)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(EXTENS1BL_LINK) $(LDLIBS) -pthread -o $@

$(BUILD)/quoinlatex: document/latex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(EXTENS1BL_LIBRARY)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/latex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(EXTENS1BL_LINK) $(LDLIBS) -pthread -o $@

$(BUILD)/quoinps: postscript/tools/mathml.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) postscript/tools/mathml.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/domtex: $(BUILD)/quointex
	cp $(BUILD)/quointex $@

$(BUILD)/domlatex: $(BUILD)/quoinlatex
	cp $(BUILD)/quoinlatex $@

$(BUILD)/document-test: document/tests/document_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/document_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/typography-test: document/tests/typography_test.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/typography_test.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/records-test: document/tests/records_test.cpp $(BUILD)/records.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/records_test.cpp $(BUILD)/records.o -o $@

$(BUILD)/function-values-test: document/tests/function_values_test.cpp $(BUILD)/functions.o $(BUILD)/records.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/function_values_test.cpp $(BUILD)/functions.o $(BUILD)/records.o -o $@

$(BUILD)/consolidation-test: document/tests/consolidation_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/consolidation_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/tex-layout-test: document/tests/tex_layout_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/tex_layout_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/resources-diagnostics-test: document/tests/resources_diagnostics_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/resources_diagnostics_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/providers-test: sdk/tests/providers_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) sdk/tests/providers_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/svg-test: document/tests/svg_test.cpp include/quoinstone/svg.hpp include/quoinstone/graphics.hpp $(BUILD)/svg.o
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/svg_test.cpp $(BUILD)/svg.o $(LDLIBS) -o $@

$(BUILD)/math-typography-test: document/tests/math_typography_test.cpp document/math_font_provider.hpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/math_typography_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

test-math: $(BUILD)/quoinlatex $(BUILD)/quoinps $(BUILD)/math-typography-test
	$(BUILD)/math-typography-test "$(CURDIR)/texlib/semantic-fonts/NotoSansMath-Regular.ttf"
	python3 document/tests/math_publishing.py $(BUILD)/quoinlatex $(BUILD)/quoinps

$(BUILD)/token-machine-test: document/tests/token_machine_test.cpp $(BUILD)/token_machine.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/token-string-test: document/tests/token_string_test.cpp $(BUILD)/token_machine.o
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BUILD)/layout-width-test: document/tests/layout_width_test.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/layout-fallback-test: document/tests/layout_fallback_test.cpp $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(TYPOGRAPHY_CPPFLAGS) $(CXXFLAGS) $^ $(LDLIBS) -o $@

$(BUILD)/extens1bl-test: integrations/extens1bl_document_test.cpp integrations/extens1bl_document.hpp $(EXTENS1BL_LIBRARY)
	$(CXX) $(CPPFLAGS) $(EXTENS1BL) $(CXXFLAGS) integrations/extens1bl_document_test.cpp $(EXTENS1BL_LINK) -o $@

$(BUILD)/press-layout-test: document/tests/press_layout_test.cpp document/press_layout.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) document/tests/press_layout_test.cpp -o $@

$(BUILD)/orient-test: document/tests/orient_test.cpp include/quoinstone/orient.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) document/tests/orient_test.cpp -o $@

$(BUILD)/token-probe: document/tests/token_probe.cpp $(BUILD)/token_machine.o
	$(CXX) $(CXXFLAGS) $^ -o $@

test-differential: $(BUILD)/token-probe
	@command -v pdftex >/dev/null || { echo "pdftex is required for differential testing"; exit 1; }
	python3 document/tests/token_differential.py $(BUILD)/token-probe pdftex

$(BUILD)/quoinverify: document/press_verify_main.cpp document/press_evidence.hpp document/press_layout.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(PRESS_PROOF_CPPFLAGS) $(CXXFLAGS) document/press_verify_main.cpp -o $@

$(BUILD)/press-evidence-test: document/tests/press_evidence_test.cpp document/press_evidence.hpp document/press_layout.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(PRESS_PROOF_CPPFLAGS) $(CXXFLAGS) document/tests/press_evidence_test.cpp -o $@

test-press-evidence: $(BUILD)/press-evidence-test $(BUILD)/quoinverify
	$(BUILD)/press-evidence-test
	$(BUILD)/press-evidence-test --emit | $(BUILD)/quoinverify -

test: $(PRESS_TEST) $(BUILD)/orient-test $(BUILD)/press-layout-test $(BUILD)/token-machine-test $(BUILD)/token-string-test $(BUILD)/layout-width-test $(BUILD)/layout-fallback-test $(BUILD)/extens1bl-test test-math $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/quoinps $(BUILD)/document-test $(BUILD)/typography-test $(BUILD)/records-test $(BUILD)/function-values-test $(BUILD)/consolidation-test $(BUILD)/tex-layout-test $(BUILD)/resources-diagnostics-test $(BUILD)/providers-test $(BUILD)/svg-test
	$(BUILD)/orient-test
	$(BUILD)/press-layout-test
	$(if $(PRESS_TEST),$(PRESS_TEST),:)
	$(BUILD)/token-machine-test
	$(BUILD)/token-string-test
	$(BUILD)/layout-width-test "$(CURDIR)/texlib/semantic-fonts/LiberationSans-Regular.ttf"
	$(BUILD)/layout-fallback-test "$(CURDIR)/texlib/semantic-fonts/LiberationSans-Regular.ttf"
	$(BUILD)/extens1bl-test
	$(BUILD)/document-test
	$(BUILD)/typography-test
	$(BUILD)/records-test
	$(BUILD)/function-values-test
	$(BUILD)/consolidation-test
	$(BUILD)/tex-layout-test
	$(BUILD)/resources-diagnostics-test
	$(BUILD)/providers-test
	$(BUILD)/svg-test
	python3 document/tests/semantic_output_test.py $(BUILD)/quoinlatex
	python3 document/tests/formats.py $(BUILD)/quoinlatex $(BUILD)/quointex $(BUILD)/quoinps
	python3 document/tests/native.py $(BUILD)/quointex $(BUILD)/quoinps
	python3 document/tests/scripts.py $(BUILD)/quointex $(BUILD)/quoinlatex
	python3 document/tests/functions.py $(BUILD)/quointex $(BUILD)/quoinlatex

clean:
	rm -rf $(BUILD)
