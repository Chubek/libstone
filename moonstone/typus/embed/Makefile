.POSIX:
CC = cc
CXX = c++
PYTHON_CONFIG = python3-config
CFLAGS = -O2 -Wall -Wextra
CXXFLAGS = -O2 -Wall -Wextra
PREFIX = /usr/local
BUILD = build

all: $(BUILD)/libtypus_embed.so

$(BUILD)/typus_embed.o: typus_embed.c typus_embed.h
	mkdir -p "$(BUILD)"
	$(CC) $(CFLAGS) -std=c11 -fPIC -pthread `$(PYTHON_CONFIG) --includes` -c typus_embed.c -o "$@"

$(BUILD)/libtypus_embed.so: $(BUILD)/typus_embed.o
	$(CC) -shared -pthread -o "$@" "$(BUILD)/typus_embed.o" `$(PYTHON_CONFIG) --embed --ldflags`

$(BUILD)/test_embed: test_embed.c $(BUILD)/typus_embed.o
	$(CC) $(CFLAGS) -std=c11 -pthread -I. test_embed.c "$(BUILD)/typus_embed.o" `$(PYTHON_CONFIG) --embed --ldflags` -o "$@"

$(BUILD)/test_embed_cpp: test_embed.cpp $(BUILD)/typus_embed.o
	$(CXX) $(CXXFLAGS) -std=c++17 -pthread -I. test_embed.cpp "$(BUILD)/typus_embed.o" `$(PYTHON_CONFIG) --embed --ldflags` -o "$@"

test: $(BUILD)/test_embed $(BUILD)/test_embed_cpp
	"$(BUILD)/test_embed" ..
	"$(BUILD)/test_embed_cpp" ..

install: all
	mkdir -p "$(DESTDIR)$(PREFIX)/include/typus" "$(DESTDIR)$(PREFIX)/lib"
	cp typus_embed.h typus_embed.hpp "$(DESTDIR)$(PREFIX)/include/typus/"
	cp "$(BUILD)/libtypus_embed.so" "$(DESTDIR)$(PREFIX)/lib/"

clean:
	rm -rf "$(BUILD)"

.PHONY: all clean install test
