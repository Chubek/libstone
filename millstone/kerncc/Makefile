# POSIX-oriented build; Shiba30 and DynLOAD are explicit dependency builds.
CXX ?= c++
CC ?= cc
CXXFLAGS ?= -O2
CFLAGS ?= -O2
ROOT ?= ../..
BUILD ?= build
PREFIX ?= /usr/local
SHIBA_INCLUDE ?= $(ROOT)/cornerstone/Shiba30/include
SHIBA_LIBDIR ?= $(PREFIX)/lib
DYNLOAD_INCLUDE ?= $(ROOT)/tourchstone/dynload
DYNLOAD_LIBDIR ?= $(PREFIX)/lib
DYNLOAD_LIB ?= tdynload
JSON_INCLUDE ?= $(ROOT)/third_party/openaipp/third_party/nlohmann-json/single_include
KERNIR = $(ROOT)/cornerstone/Amalgam8/KernIR
INCLUDES = -Iinclude -I$(KERNIR)/include -I$(JSON_INCLUDE) -I$(SHIBA_INCLUDE) \
 -I$(DYNLOAD_INCLUDE) -I$(ROOT)/tourchstone/dynidl/include -I$(ROOT)/cornerstone/Amalgam8 \
 -I$(ROOT)/firestone -I$(ROOT)/firestone/libdsl -I$(ROOT)/millstone/kernels
KFILES = model codec amir interface native registry wasm
CFILES = options frontend catalog c_api
KOBJS = $(KFILES:%=$(BUILD)/kir_%.o)
COBJS = $(CFILES:%=$(BUILD)/kcc_%.o)
OBJS = $(KOBJS) $(COBJS) $(BUILD)/hash.o
LINK = -L$(SHIBA_LIBDIR) -lshiba30 -L$(DYNLOAD_LIBDIR) -l$(DYNLOAD_LIB) \
 -Wl,-rpath,$(SHIBA_LIBDIR) -Wl,-rpath,$(DYNLOAD_LIBDIR)
LOCAL = -L$(BUILD) -lkerncc -Wl,-rpath,'$$ORIGIN:$$ORIGIN/../lib'
.PHONY: all clean check install
all: $(BUILD)/kerncc $(BUILD)/kernir
$(BUILD):
	mkdir -p "$@"
$(BUILD)/kir_%.o: $(KERNIR)/src/%.cpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC -MMD -MP $(INCLUDES) -c "$<" -o "$@"
$(BUILD)/kcc_%.o: src/%.cpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -fPIC -MMD -MP $(INCLUDES) -c "$<" -o "$@"
$(BUILD)/hash.o: $(KERNIR)/src/hash.c | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -fPIC -MMD -MP $(INCLUDES) -c "$<" -o "$@"
$(BUILD)/libkerncc.so: $(OBJS)
	$(CXX) -shared $(LDFLAGS) -o "$@" $(OBJS) $(LINK)
$(BUILD)/kerncc: tools/kerncc.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/kernir: tools/kernir.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) $(LINK) -o "$@"
install: all
	install -d "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/lib" "$(DESTDIR)$(PREFIX)/include/kerncc" "$(DESTDIR)$(PREFIX)/include/kernir" "$(DESTDIR)$(PREFIX)/include/dynidl"
	install -m 755 "$(BUILD)/kerncc" "$(BUILD)/kernir" "$(DESTDIR)$(PREFIX)/bin"
	install -m 755 "$(BUILD)/libkerncc.so" "$(DESTDIR)$(PREFIX)/lib"
	install -m 644 include/kerncc/* "$(DESTDIR)$(PREFIX)/include/kerncc/"
	install -m 644 $(KERNIR)/include/kernir/* "$(DESTDIR)$(PREFIX)/include/kernir/"
	install -m 644 $(ROOT)/tourchstone/dynidl/include/dynidl/* "$(DESTDIR)$(PREFIX)/include/dynidl/"
clean:
	rm -rf "$(BUILD)"
-include $(OBJS:.o=.d)
NEOTMG ?= $(abspath $(ROOT)/cornerstone/NeoTMG/bin/neotmg)
$(BUILD)/sdk-test: tests/sdk.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) $(LINK) -o "$@"
$(BUILD)/abi-test: tests/c_api.c $(BUILD)/libkerncc.so
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/catalog-regression: tests/catalog_frontend_regression.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/export-regression: tests/export_frontend_regression.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/codec-regression: $(KERNIR)/tests/codec_boundaries.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/sdk-options-test: tests/sdk_options.c $(BUILD)/libkerncc.so
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
$(BUILD)/sdk-filters-test: tests/sdk_filters.cpp $(BUILD)/libkerncc.so
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 $(INCLUDES) "$<" $(LDFLAGS) $(LOCAL) -o "$@"
check: all $(BUILD)/sdk-test $(BUILD)/abi-test $(BUILD)/catalog-regression $(BUILD)/export-regression $(BUILD)/codec-regression $(BUILD)/sdk-options-test $(BUILD)/sdk-filters-test
	sh tests/check.sh "$(abspath $(BUILD)/kerncc)" "$(abspath $(BUILD)/kernir)" "$(abspath $(BUILD)/sdk-test)" "$(abspath $(BUILD)/abi-test)" "$(abspath $(ROOT)/millstone)" "$(NEOTMG)"
	"$(BUILD)/catalog-regression" "$(abspath $(ROOT)/millstone)"
	"$(BUILD)/export-regression"
	"$(BUILD)/codec-regression"
	"$(BUILD)/sdk-options-test"
	"$(BUILD)/sdk-filters-test"
