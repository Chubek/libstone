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

OBJECTS = $(BUILD)/token_machine.o $(BUILD)/compiler.o $(BUILD)/layout.o $(BUILD)/render.o $(BUILD)/math.o $(BUILD)/kernels.o $(BUILD)/tex_c.o

all: $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/domtex $(BUILD)/domlatex $(BUILD)/quoinps

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/token_machine.o: document/token_machine.cpp document/token_machine.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/token_machine.cpp -o $@

$(BUILD)/compiler.o: document/compiler.cpp document/token_machine.hpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/compiler.cpp -o $@

$(BUILD)/layout.o: document/layout.cpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp layout/smt_line_break.h ../headstone/SMTLIB2/include/smtlib2/lia_solver.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/layout.cpp -o $@

$(BUILD)/render.o: document/render.cpp include/quoinstone/document.hpp include/quoinstone/math.hpp postscript/include/postscript/math.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/render.cpp -o $@

$(BUILD)/kernels.o: document/kernels.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c document/kernels.c -o $@

$(BUILD)/tex_c.o: sdk/tex_c.cpp include/quoinstone/tex_c.h include/quoinstone/tex.hpp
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

$(BUILD)/cli.o: document/main.cpp include/quoinstone/document.hpp include/quoinstone/trusted_scripts.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CCAMR) $(CXXFLAGS) -c document/main.cpp -o $@

$(BUILD)/quointex: document/tex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/quoinlatex: document/latex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/latex_main.cpp $(BUILD)/cli.o $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

$(BUILD)/quoinps: postscript/tools/mathml.cpp $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) postscript/tools/mathml.cpp $(BUILD)/libquoinpsmath.a -o $@

$(BUILD)/domtex: $(BUILD)/quointex
	cp $(BUILD)/quointex $@

$(BUILD)/domlatex: $(BUILD)/quoinlatex
	cp $(BUILD)/quoinlatex $@

$(BUILD)/document-test: document/tests/document_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/document_test.cpp $(BUILD)/libquoinlatex.a $(BUILD)/libquoinstone.a $(BUILD)/libquoinpsmath.a $(LDLIBS) -o $@

test: $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/quoinps $(BUILD)/document-test
	$(BUILD)/document-test
	python3 document/tests/formats.py $(BUILD)/quoinlatex $(BUILD)/quointex $(BUILD)/quoinps

clean:
	rm -rf $(BUILD)
