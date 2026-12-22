.POSIX:
CC = cc
CXX = c++
AR = ar
CFLAGS = -O2 -std=c11
CXXFLAGS = -O2 -std=c++20 -Wall -Wextra
CPPFLAGS = -Iinclude -I../firestone -I../millstone/kernels
LDFLAGS =
LDLIBS = -ldl
BUILD = build
CCAMR = -DQUOINSTONE_ENABLE_CCAMR=1 -I../headstone/CCAMR/include

OBJECTS = $(BUILD)/token_machine.o $(BUILD)/compiler.o $(BUILD)/layout.o $(BUILD)/render.o $(BUILD)/kernels.o

all: $(BUILD)/quointex $(BUILD)/quoinlatex $(BUILD)/domtex $(BUILD)/domlatex

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/token_machine.o: document/token_machine.cpp document/token_machine.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/token_machine.cpp -o $@

$(BUILD)/compiler.o: document/compiler.cpp document/token_machine.hpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/compiler.cpp -o $@

$(BUILD)/layout.o: document/layout.cpp include/quoinstone/document.hpp layout/smt_line_break.h ../headstone/SMTLIB2/include/smtlib2/lia_solver.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/layout.cpp -o $@

$(BUILD)/render.o: document/render.cpp include/quoinstone/document.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c document/render.cpp -o $@

$(BUILD)/kernels.o: document/kernels.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c document/kernels.c -o $@

$(BUILD)/libquoinstone.a: $(OBJECTS)
	$(AR) rcs $@ $(OBJECTS)

$(BUILD)/quointex: document/main.cpp include/quoinstone/document.hpp include/quoinstone/trusted_scripts.hpp $(BUILD)/libquoinstone.a
	$(CXX) $(CPPFLAGS) $(CCAMR) $(CXXFLAGS) $(LDFLAGS) document/main.cpp $(BUILD)/libquoinstone.a $(LDLIBS) -o $@

$(BUILD)/quoinlatex: $(BUILD)/quointex
	cp $(BUILD)/quointex $@

$(BUILD)/domtex: $(BUILD)/quointex
	cp $(BUILD)/quointex $@

$(BUILD)/domlatex: $(BUILD)/quointex
	cp $(BUILD)/quointex $@

$(BUILD)/document-test: document/tests/document_test.cpp $(BUILD)/libquoinstone.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) document/tests/document_test.cpp $(BUILD)/libquoinstone.a $(LDLIBS) -o $@

test: $(BUILD)/quointex $(BUILD)/document-test
	$(BUILD)/document-test
	python3 document/tests/formats.py $(BUILD)/quointex

clean:
	rm -rf $(BUILD)
