CXX = c++
AR = ar
CXXFLAGS = -std=c++17 -O2 -g -fPIC -Wall -Wextra -Wpedantic
CFLAGS = -std=c99 -O2 -g -Wall -Wextra -Wpedantic
CPPFLAGS = -Iinclude -DMACHINA_INCLUDE_DIR=\"$(CURDIR)/include\"
LDFLAGS =
LDLIBS = -ldl
PREFIX = /usr/local
BUILD_DIR = build
LIBSRC = grammar semantics compiler engine jit project c_api
LIBOBJ = $(LIBSRC:%=$(BUILD_DIR)/%.o)
HEADERS = $(wildcard include/machina/*.hpp include/machina/*.h)
VERSION = $(file <VERSION)

all: $(BUILD_DIR)/machina $(BUILD_DIR)/libmachina.a $(BUILD_DIR)/libmachina.so

$(BUILD_DIR):
	mkdir -p "$@"

$(BUILD_DIR)/%.o: src/%.cpp $(HEADERS) src/internal.hpp | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/main.o: src/main.cpp $(HEADERS) src/internal.hpp VERSION | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) -DMACHINA_VERSION=\"$(VERSION)\" $(CXXFLAGS) -c $< -o $@

$(BUILD_DIR)/libmachina.a: $(LIBOBJ)
	$(AR) rcs $@ $^

$(BUILD_DIR)/libmachina.so: $(LIBOBJ)
	$(CXX) $(LDFLAGS) -shared -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/machina: $(BUILD_DIR)/main.o $(BUILD_DIR)/libmachina.a
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/test: tests/test.cpp $(BUILD_DIR)/libmachina.a $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(LDFLAGS) -o $@ $< $(BUILD_DIR)/libmachina.a $(LDLIBS)

$(BUILD_DIR)/c_api_test.o: tests/c_api.c include/machina/machina.h | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/c_api_test: $(BUILD_DIR)/c_api_test.o $(BUILD_DIR)/libmachina.a
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD_DIR)/c_api_shared_test: $(BUILD_DIR)/c_api_test.o $(BUILD_DIR)/libmachina.so
	$(CXX) $(LDFLAGS) -o $@ $< -L$(BUILD_DIR) -lmachina -Wl,-rpath,'$$ORIGIN' $(LDLIBS)

test: all $(BUILD_DIR)/test $(BUILD_DIR)/c_api_test $(BUILD_DIR)/c_api_shared_test
	"$(BUILD_DIR)/test"
	"$(BUILD_DIR)/c_api_test"
	"$(BUILD_DIR)/c_api_shared_test"
	MACHINA_TEST_BINARY="$(BUILD_DIR)/machina" sh tests/cli.sh

install: all
	mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/lib" "$(DESTDIR)$(PREFIX)/include/machina"
	cp "$(BUILD_DIR)/machina" "$(DESTDIR)$(PREFIX)/bin/"
	cp "$(BUILD_DIR)/libmachina.a" "$(BUILD_DIR)/libmachina.so" "$(DESTDIR)$(PREFIX)/lib/"
	cp include/machina/*.hpp include/machina/*.h "$(DESTDIR)$(PREFIX)/include/machina/"

clean:
	rm -rf build

.PHONY: all test install clean
