.POSIX:
CXX = c++
CC = cc
AR = ar
CXXFLAGS = -O1 -Wall -Wextra -Wpedantic
CFLAGS = -O2
ROOT = ../..
BUILD = build
CPPFLAGS = -Iinclude -I$(ROOT)/cornerstone/Henpeck -I$(ROOT)/firestone -I$(ROOT)/headstone/SMTLIB2/include -I$(ROOT)/third_party/equinox-ng -I$(ROOT)/third_party/sfsexp/src
SEXP = $(ROOT)/third_party/sfsexp/src
SEXP_OBJS = $(BUILD)/cstring.o $(BUILD)/event_temp.o $(BUILD)/faststack.o $(BUILD)/io.o $(BUILD)/parser.o $(BUILD)/sexp.o $(BUILD)/sexp_memory.o $(BUILD)/sexp_ops.o $(BUILD)/sexp_vis.o
all: $(BUILD)/besynth
$(BUILD)/cstring.o: $(SEXP)/cstring.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/cstring.c -o $@
$(BUILD)/event_temp.o: $(SEXP)/event_temp.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/event_temp.c -o $@
$(BUILD)/faststack.o: $(SEXP)/faststack.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/faststack.c -o $@
$(BUILD)/io.o: $(SEXP)/io.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/io.c -o $@
$(BUILD)/parser.o: $(SEXP)/parser.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/parser.c -o $@
$(BUILD)/sexp.o: $(SEXP)/sexp.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/sexp.c -o $@
$(BUILD)/sexp_memory.o: $(SEXP)/sexp_memory.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/sexp_memory.c -o $@
$(BUILD)/sexp_ops.o: $(SEXP)/sexp_ops.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/sexp_ops.c -o $@
$(BUILD)/sexp_vis.o: $(SEXP)/sexp_vis.c
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $(SEXP)/sexp_vis.c -o $@
$(BUILD)/libarchbe_sexp.a: $(SEXP_OBJS)
	$(AR) rcs $@ $(SEXP_OBJS)
$(BUILD)/besynth: IRSynth/src/besynth.cpp IRSynth/include/archbe/IRSynth.hpp include/archbe/IRSynth.hpp $(BUILD)/libarchbe_sexp.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 IRSynth/src/besynth.cpp $(BUILD)/libarchbe_sexp.a -o $@
check: all
	PYTHONPATH=. python3 -B -m unittest discover -s tests
clean:
	rm -rf $(BUILD)
