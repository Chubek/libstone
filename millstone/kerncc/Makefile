.POSIX:
# POSIX make syntax; the shared library and linker options target Linux.
CC = cc
CXX = c++
CFLAGS = -O2
CXXFLAGS = -O2
ROOT = ../..
BUILD = build
PREFIX = /usr/local
SHIBA_INCLUDE = $(ROOT)/cornerstone/Shiba30/include
SHIBA_LIBDIR = $(PREFIX)/lib
DYNLOAD_INCLUDE = $(ROOT)/tourchstone/dynload
DYNLOAD_LIBDIR = $(PREFIX)/lib
DYNLOAD_LIB = tdynload
JSON_INCLUDE = $(ROOT)/third_party/openaipp/third_party/nlohmann-json/single_include
NEOTMG = $(ROOT)/cornerstone/NeoTMG/bin/neotmg
KERNIR = $(ROOT)/cornerstone/Amalgam8/KernIR
INCLUDES = -Iinclude -I$(KERNIR)/include -I$(JSON_INCLUDE) -I$(SHIBA_INCLUDE) \
 -I$(DYNLOAD_INCLUDE) -I$(ROOT)/tourchstone/dynidl/include -I$(ROOT)/cornerstone/Amalgam8 \
 -I$(ROOT)/firestone -I$(ROOT)/firestone/libdsl -I$(ROOT)/millstone/kernels
LINK = -L$(SHIBA_LIBDIR) -lshiba30 -L$(DYNLOAD_LIBDIR) -l$(DYNLOAD_LIB) \
 -Wl,-rpath,$(SHIBA_LIBDIR) -Wl,-rpath,$(DYNLOAD_LIBDIR)
LOCAL = -L$(BUILD) -lkerncc -Wl,-rpath,'$$ORIGIN:$$ORIGIN/../lib'
OBJS = $(BUILD)/kir_model.o $(BUILD)/kir_codec.o $(BUILD)/kir_amir.o \
 $(BUILD)/kir_interface.o $(BUILD)/kir_native.o $(BUILD)/kir_registry.o $(BUILD)/kir_wasm.o \
 $(BUILD)/kcc_options.o $(BUILD)/kcc_frontend.o $(BUILD)/kcc_catalog.o $(BUILD)/kcc_c_api.o $(BUILD)/hash.o
# Explicit shared headers: changes trigger conservative recompilation.
HEADERS = include/kerncc/kerncc.h include/kerncc/kerncc.hpp include/kerncc/catalog.hpp \
 $(KERNIR)/include/kernir/model.hpp $(KERNIR)/include/kernir/backend.hpp \
 $(ROOT)/tourchstone/dynidl/include/dynidl/krnidl.hpp \
 $(ROOT)/cornerstone/Amalgam8/Amalgam8Base.hpp $(ROOT)/millstone/kernels/mulib-sha.h \
 $(SHIBA_INCLUDE)/shiba30.h $(SHIBA_INCLUDE)/shiba30_policy.h $(SHIBA_INCLUDE)/shiba30_semantic.h \
 $(JSON_INCLUDE)/nlohmann/json.hpp

all: $(BUILD)/kerncc $(BUILD)/kernir FORCE
FORCE:
$(OBJS): $(HEADERS)
$(BUILD)/kir_model.o: $(KERNIR)/src/model.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/model.cpp" -o "$@"
$(BUILD)/kir_codec.o: $(KERNIR)/src/codec.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/codec.cpp" -o "$@"
$(BUILD)/kir_amir.o: $(KERNIR)/src/amir.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/amir.cpp" -o "$@"
$(BUILD)/kir_interface.o: $(KERNIR)/src/interface.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/interface.cpp" -o "$@"
$(BUILD)/kir_native.o: $(KERNIR)/src/native.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/native.cpp" -o "$@"
$(BUILD)/kir_registry.o: $(KERNIR)/src/registry.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/registry.cpp" -o "$@"
$(BUILD)/kir_wasm.o: $(KERNIR)/src/wasm.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c "$(KERNIR)/src/wasm.cpp" -o "$@"
$(BUILD)/kcc_options.o: src/options.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c src/options.cpp -o "$@"
$(BUILD)/kcc_frontend.o: src/frontend.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c src/frontend.cpp -o "$@"
$(BUILD)/kcc_catalog.o: src/catalog.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c src/catalog.cpp -o "$@"
$(BUILD)/kcc_c_api.o: src/c_api.cpp
	mkdir -p "$(BUILD)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC $(INCLUDES) -c src/c_api.cpp -o "$@"
$(BUILD)/hash.o: $(KERNIR)/src/hash.c
	mkdir -p "$(BUILD)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -fPIC $(INCLUDES) -c "$(KERNIR)/src/hash.c" -o "$@"
$(BUILD)/libkerncc.so: $(OBJS)
	$(CXX) -shared $(LDFLAGS) -o "$@" $(OBJS) $(LINK)
$(BUILD)/kerncc: tools/kerncc.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tools/kerncc.cpp $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/kernir: tools/kernir.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tools/kernir.cpp $(LDFLAGS) $(LOCAL) $(LINK) -o "$@"
install: all FORCE
	mkdir -p "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/lib" "$(DESTDIR)$(PREFIX)/include/kerncc" "$(DESTDIR)$(PREFIX)/include/kernir" "$(DESTDIR)$(PREFIX)/include/dynidl"
	cp "$(BUILD)/kerncc" "$(BUILD)/kernir" "$(DESTDIR)$(PREFIX)/bin/"
	cp "$(BUILD)/libkerncc.so" "$(DESTDIR)$(PREFIX)/lib/"
	cp include/kerncc/* "$(DESTDIR)$(PREFIX)/include/kerncc/"
	cp $(KERNIR)/include/kernir/* "$(DESTDIR)$(PREFIX)/include/kernir/"
	cp $(ROOT)/tourchstone/dynidl/include/dynidl/* "$(DESTDIR)$(PREFIX)/include/dynidl/"
	chmod 755 "$(DESTDIR)$(PREFIX)/bin/kerncc" "$(DESTDIR)$(PREFIX)/bin/kernir" "$(DESTDIR)$(PREFIX)/lib/libkerncc.so"
	for f in include/kerncc/*; do chmod 644 "$(DESTDIR)$(PREFIX)/include/kerncc/$${f##*/}"; done
	for f in $(KERNIR)/include/kernir/*; do chmod 644 "$(DESTDIR)$(PREFIX)/include/kernir/$${f##*/}"; done
	for f in $(ROOT)/tourchstone/dynidl/include/dynidl/*; do chmod 644 "$(DESTDIR)$(PREFIX)/include/dynidl/$${f##*/}"; done
clean: FORCE
	rm -rf "$(BUILD)"
$(BUILD)/sdk-test: tests/sdk.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tests/sdk.cpp $(LDFLAGS) $(LOCAL) $(LINK) -o "$@"
$(BUILD)/abi-test: tests/c_api.c $(BUILD)/libkerncc.so $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(INCLUDES) tests/c_api.c $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/catalog-regression: tests/catalog_frontend_regression.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tests/catalog_frontend_regression.cpp $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/export-regression: tests/export_frontend_regression.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tests/export_frontend_regression.cpp $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/codec-regression: $(KERNIR)/tests/codec_boundaries.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) $(KERNIR)/tests/codec_boundaries.cpp $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/semantic-cfg-regression: $(KERNIR)/tests/semantic_cfg.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) $(KERNIR)/tests/semantic_cfg.cpp $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/sdk-options-test: tests/sdk_options.c $(BUILD)/libkerncc.so $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(INCLUDES) tests/sdk_options.c $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/sdk-filters-test: tests/sdk_filters.cpp $(BUILD)/libkerncc.so $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tests/sdk_filters.cpp $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/bridge-test: tests/bridge.cpp $(BUILD)/libkerncc.so $(HEADERS) $(ROOT)/tourchstone/dynidl/include/dynidl/bridge.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) tests/bridge.cpp $(LDFLAGS) $(LOCAL) $(LINK) -o "$@"
check: all $(BUILD)/sdk-test $(BUILD)/abi-test $(BUILD)/catalog-regression $(BUILD)/export-regression $(BUILD)/codec-regression $(BUILD)/semantic-cfg-regression $(BUILD)/sdk-options-test $(BUILD)/sdk-filters-test $(BUILD)/bridge-test FORCE
	sh tests/check.sh "`cd "$(BUILD)" && pwd`/kerncc" "`cd "$(BUILD)" && pwd`/kernir" "`cd "$(BUILD)" && pwd`/sdk-test" "`cd "$(BUILD)" && pwd`/abi-test" "`cd "$(ROOT)/millstone" && pwd`" "$(NEOTMG)"
	"$(BUILD)/catalog-regression" "`cd "$(ROOT)/millstone" && pwd`"
	"$(BUILD)/export-regression"
	"$(BUILD)/codec-regression"
	"$(BUILD)/semantic-cfg-regression"
	"$(BUILD)/sdk-options-test"
	"$(BUILD)/sdk-filters-test"
	"$(BUILD)/bridge-test" "$(NEOTMG)"
	if command -v node >/dev/null 2>&1; then \
	  CC="$(CC)" sh tests/lowering_branch_regression.sh "$(BUILD)/kerncc" "$(BUILD)/kernir"; \
	else \
	  echo "SKIP: Node not available for Wasm branch regression"; \
	fi
