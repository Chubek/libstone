STONE = ../..
BUILD = build
TILLY_PRELUDES = Proc,Env,Type,Expr,SExpr,booleans,string,integer
CC = cc
CXX = c++
INC = -Iinclude -I$(BUILD) -I$(STONE)/headstone/CCAMR/include -I$(STONE)/firestone/liblr -I$(STONE)/third_party/cpp-httplib -Isrc -Isrc/sdk
ASDL = $(STONE)/cornerstone/ASDL/scripts/asdl.pl
AUROCKS = $(STONE)/cornerstone/Aurocks/scripts/aurocks.pl
MODULES = symbols/booleans.lua symbols/integer.lua symbols/string.lua std/parsers/peg.lua std/ir/markup.lua std/io/file.lua std/io/path.lua std/text/string.lua std/imperative/proc.lua std/expr/arithmetic.lua std/data/sexpr.lua std/system/core.lua std/system/process.lua std/system/fd.lua std/types/core.lua std/system/env.lua std/system/dynamic.lua std/web/http.lua std/web/html.lua std/web/json.lua schemas/CLISpecs.schema.json@v1
all: $(BUILD)/tilly
	$(BUILD)/tilly check examples/MD2HTML.tly
$(BUILD)/TillyAST.h: Tilly.asdl $(ASDL)
	mkdir -p $(BUILD)
	perl $(ASDL) --header $@ --source $(BUILD)/TillyAST.c Tilly.asdl
$(BUILD)/ast.o: $(BUILD)/TillyAST.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -c $(BUILD)/TillyAST.c -o $@
$(BUILD)/parser.o: Tilly.g $(AUROCKS) $(BUILD)/TillyAST.h
	perl $(AUROCKS) --no-strpool Tilly.g > $(BUILD)/TillyParser.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -c $(BUILD)/TillyParser.c -o $@
CLOSURE_MODULE = std/imperative/closure.lua
$(BUILD)/bundle.o: $(CLOSURE_MODULE) $(MODULES) src/bundle.pl
	mkdir -p $(BUILD)
	perl src/bundle.pl --output $(BUILD)/bundle.cpp $(CLOSURE_MODULE) $(MODULES)
	$(CXX) $(CXXFLAGS) -c $(BUILD)/bundle.cpp -o $@
$(BUILD)/engine_source.o: src/engine.lua src/embed.pl
	mkdir -p $(BUILD)
	perl src/embed.pl tilly_engine_source src/engine.lua $(BUILD)/engine_source.cpp
	$(CXX) $(CXXFLAGS) -c $(BUILD)/engine_source.cpp -o $@
$(BUILD)/sdk-%.o: src/sdk/%.cpp src/sdk/internal.hpp src/sdk/host.hpp src/meta.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c $< -o $@
$(BUILD)/sdk-kernels.o: src/sdk/kernels.hpp
$(BUILD)/sdk-executor.o: src/sdk/kernels.hpp
$(BUILD)/sdk-host.o: $(STONE)/firestone/liblr/PEG.hpp $(STONE)/firestone/liblr/EBNF.hpp
$(BUILD)/main.o: src/main.cpp src/manifest.hpp src/marble.hpp $(BUILD)/TillyAST.h $(BUILD)/preludes.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -include $(BUILD)/preludes.h -c src/main.cpp -o $@
$(BUILD)/manifest.o: src/manifest.cpp src/manifest.hpp src/manifest_data.hpp src/meta_syntax.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CXXFLAGS) $(INC) -I$(STONE)/third_party/valijson/include -I$(STONE)/third_party/libshell/third_party/taskflow/3rd-party -std=c++20 -c src/manifest.cpp -o $@
$(BUILD)/system.o: src/system.cpp src/system.hpp src/meta.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c src/system.cpp -o $@
$(BUILD)/meta.o: src/meta.cpp src/meta.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -I$(STONE)/third_party/libshell/third_party/taskflow/3rd-party -std=c++20 -c $< -o $@
$(BUILD)/web.o: src/web.cpp src/web.hpp $(BUILD)/TillyAST.h $(STONE)/third_party/cpp-httplib/httplib.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c src/web.cpp -o $@
MARBLE_INCLUDES = -I$(STONE)/third_party/tomlc99 -I$(STONE)/millstone/kernels -I$(STONE)/third_party/libshell/third_party/taskflow/3rd-party
$(BUILD)/marble.o: src/marble.cpp src/marble.hpp src/manifest_data.hpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(MARBLE_INCLUDES) -std=c++20 -c $< -o $@
$(BUILD)/marble-sha.o: src/marble_sha.c $(STONE)/millstone/kernels/mulib-sha.h $(STONE)/millstone/kernels/detail/mulib-hash-core.h
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(MARBLE_INCLUDES) -std=c11 -c $< -o $@
$(BUILD)/marble-toml.o: $(STONE)/third_party/tomlc99/toml.c $(STONE)/third_party/tomlc99/toml.h
	mkdir -p $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -c $< -o $@
$(BUILD)/marble-schema.o: schemas/Marble.schema.json@v1 src/embed.pl
	mkdir -p $(BUILD)
	perl src/embed.pl tilly_marble_schema $< $(BUILD)/marble_schema.cpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $(BUILD)/marble_schema.cpp -o $@
$(BUILD)/tilly: $(BUILD)/marble.o $(BUILD)/marble-sha.o $(BUILD)/marble-toml.o $(BUILD)/marble-schema.o $(BUILD)/main.o $(BUILD)/manifest.o $(BUILD)/system.o $(BUILD)/web.o $(BUILD)/meta.o $(BUILD)/parser.o $(BUILD)/ast.o $(BUILD)/bundle.o $(BUILD)/engine_source.o $(BUILD)/sdk-value.o $(BUILD)/sdk-diagnostics.o $(BUILD)/sdk-environ.o $(BUILD)/sdk-directive.o $(BUILD)/sdk-frontend.o $(BUILD)/sdk-loader.o $(BUILD)/sdk-intrin.o $(BUILD)/sdk-ffi.o $(BUILD)/sdk-kernels.o $(BUILD)/sdk-executor.o $(BUILD)/sdk-host.o $(BUILD)/sdk-sdk.o
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS) -ldl -lyaml -pthread
.PHONY: test-meta
test: test-meta
test-meta: $(BUILD)/tilly
	sh tests/meta.sh $(BUILD)/tilly .

test: all
	sh tests/sdk/run.sh $(BUILD)/tilly .
	sh tests/run.sh $(BUILD)/tilly .
	sh tests/stdlib.sh $(BUILD)/tilly .
	python3 tests/web.py $(BUILD)/tilly .

.PHONY: FORCE
$(BUILD)/preludes.h: FORCE
	mkdir -p $(BUILD)
	printf '#define TILLY_PRELUDES "%s"\n' '$(TILLY_PRELUDES)' > $@.tmp
	cmp -s $@ $@.tmp || cp $@.tmp $@
	rm -f $@.tmp


$(BUILD)/closure_cells: tests/closure_cells.cpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 $< -o $@ -ldl

.PHONY: test-closures
test: test-closures
test-closures: $(BUILD)/tilly $(BUILD)/closure_cells
	sh tests/closures.sh $(BUILD)/tilly .
	$(BUILD)/closure_cells std/imperative/closure.lua tests/closure_cells.lua

# Opt-in kernel integration test: it needs a Cephyr executable and a host C
# compiler, so it is not part of the default `test` target.
CEPHYR ?= cephyr
.PHONY: test-kernels
test-kernels: $(BUILD)/tilly
	@command -v "$(CC)" >/dev/null 2>&1 || { \
		echo "test-kernels: host C compiler not found: $(CC)" >&2; \
		echo "test-kernels: set CC=/path/to/cc" >&2; exit 1; }
	@command -v "$(CEPHYR)" >/dev/null 2>&1 || { \
		echo "test-kernels: Cephyr executable not found: $(CEPHYR)" >&2; \
		echo "test-kernels: pass CEPHYR=/path/to/cephyr" >&2; exit 1; }
	CC="$(CC)" AR="$(AR)" sh tests/kernels.sh $(BUILD)/tilly "$(CEPHYR)"

.PHONY: test-marble
test: test-marble
test-marble: $(BUILD)/tilly
	sh tests/marble.sh "$(BUILD)/tilly"
