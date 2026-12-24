# Dependency-light native build. CMake remains available for Xtl/CCAMR/DWARF.
.POSIX:
CC = cc
CXX = c++
AR = ar
CFLAGS = -O2 -Wall -Wextra -Wpedantic
CXXFLAGS = -O2 -Wall -Wextra -Wpedantic
CPPFLAGS =
LDLIBS = -lz -ldl
CORE = buffstream.o strings.o sections.o builder.o names.o relocation.o backpatch.o \
 readobj.o inspect_elf.o writeobj.o dumpobj.o obj2sexp.o sexp2obj.o relpos.o memorymap.o \
 shared.o runtime.o spectxl.o pathsolve.o posdep.o ldscript.o api.o dwarfemit.o dwarfsym.o \
 sdk.o jit.o plugin.o native.o stdspec.o
KERNEL = plugins/kernel.o plugins/kernel_inputs.o plugins/kernel_partial.o plugins/kernel_script.o \
 plugins/kernel_image.o plugins/kernel_build_id.o
all: objchain objchain-driver.so objchain-lto.so objchain-kernel.so

.c.o:
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -fPIC -I. -c $< -o $@
native.o: native.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -fPIC -c native.cpp -o $@
stdspec.o: stdspec.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -fPIC -c stdspec.cpp -o $@
$(CORE) startup.o: objchain.h stdspec.h objchain_api.h objchain_sdk.h objchain_plugin.h sdk_internal.h
libobjchain.a: $(CORE)
	$(AR) rcs $@ $(CORE)
objchain: startup.o libobjchain.a
	$(CXX) $(LDFLAGS) -o $@ startup.o libobjchain.a $(LDLIBS)
objchain-driver.so: plugins/driver.c objchain_plugin.h objchain_api.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -fPIC -shared -I. $(LDFLAGS) -o $@ plugins/driver.c
objchain-lto.so: plugins/lto.c objchain_plugin.h objchain_api.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -fPIC -shared -I. $(LDFLAGS) -o $@ plugins/lto.c
$(KERNEL): plugins/kernel_internal.h objchain.h objchain_plugin.h objchain_api.h
objchain-kernel.so: $(KERNEL) libobjchain.a
	$(CXX) $(LDFLAGS) -shared -o $@ $(KERNEL) libobjchain.a $(LDLIBS)
check: all
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -c tests/unit.c -o unit-test.o
	$(CXX) $(LDFLAGS) -o unit-test unit-test.o libobjchain.a $(LDLIBS)
	./unit-test
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -c tests/api.c -o api-test.o
	$(CC) -c tests/api_fixture.c -o api-fixture.o
	$(CXX) $(LDFLAGS) -o api-test api-test.o libobjchain.a $(LDLIBS)
	./api-test api-fixture.o
	$(CC) $(CPPFLAGS) $(CFLAGS) -I. -c tests/sdk.c -o sdk-test.o
	$(CXX) $(LDFLAGS) -o sdk-test sdk-test.o libobjchain.a $(LDLIBS)
	./sdk-test
	set -e; for case in roundtrip targets partial static malformed host; do \
	   python3 tests/check.py $$case "$$(pwd)/objchain" "$(CC)"; done
	python3 tests/test_wrappers.py
	python3 tests/regression_integration.py "$$(pwd)/objchain" "$(CC)"
	python3 tests/extensions.py "$$(pwd)/objchain" "$(CC)"
	python3 tests/plugins.py "$$(pwd)/objchain" "$(CC)" "$$(pwd)/objchain-driver.so" "$$(pwd)/objchain-lto.so" || test $$? -eq 77
	python3 tests/kernel_link.py "$$(pwd)/objchain" "$(CC)" "$$(pwd)/objchain-kernel.so" || test $$? -eq 77
clean:
	rm -f $(CORE) $(KERNEL) startup.o libobjchain.a objchain objchain-driver.so objchain-lto.so objchain-kernel.so \
	  unit-test.o unit-test api-test.o api-test api-fixture.o sdk-test.o sdk-test
