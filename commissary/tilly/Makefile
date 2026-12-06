STONE = ../..
BUILD = build
TILLY_PRELUDES = Proc,Env,Type,Expr,SExpr,booleans,string,integer
CC = cc
CXX = c++
INC = -Iinclude -I$(BUILD) -I$(STONE)/headstone/CCAMR/include -I$(STONE)/millstone/kernels -Isrc -Isrc/sdk
ASDL = $(STONE)/cornerstone/ASDL/scripts/asdl.pl
AUROCKS = $(STONE)/cornerstone/Aurocks/scripts/aurocks.pl
CEPHYR ?= $(STONE)/build/cephyr-mir-make/cephyr
DOMAINLET_SPECS = $(wildcard domainlet-src/*.domain)
DOMAINLET_FILES = $(patsubst domainlet-src/%.domain,domainlets/%.lua,$(DOMAINLET_SPECS))
MODULES = symbols/booleans.lua symbols/integer.lua symbols/string.lua std/parsers/peg.lua std/ir/markup.lua std/io/file.lua std/io/path.lua std/text/string.lua std/imperative/proc.lua std/expr/arithmetic.lua std/data/sexpr.lua std/system/core.lua std/system/process.lua std/system/fd.lua std/types/core.lua std/system/env.lua std/system/dynamic.lua std/web/http.lua std/web/html.lua std/web/json.lua schemas/CLISpecs.schema.json@v1
SDK = src/sdk/value.cpp src/sdk/diagnostics.cpp src/sdk/environ.cpp src/sdk/directive.cpp \
      src/sdk/frontend.cpp src/sdk/loader.cpp src/sdk/intrin.cpp src/sdk/kernel.cpp \
      src/sdk/ffi.cpp src/sdk/executor.cpp src/sdk/host.cpp src/sdk/sdk.cpp

all: $(BUILD)/tilly $(BUILD)/tilly-kernels.so $(BUILD)/tilly-kernels.sexp
	$(BUILD)/tilly check examples/MD2HTML.tly
$(BUILD)/TillyAST.h: Tilly.asdl $(ASDL)
	mkdir -p $(BUILD)
	perl $(ASDL) --header $@ --source $(BUILD)/TillyAST.c Tilly.asdl
$(BUILD)/ast.o: $(BUILD)/TillyAST.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -c $(BUILD)/TillyAST.c -o $@
$(BUILD)/kernels.o: src/kernels.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -c src/kernels.c -o $@
$(BUILD)/parser.o: Tilly.g $(AUROCKS) $(BUILD)/TillyAST.h
	perl $(AUROCKS) --no-strpool Tilly.g > $(BUILD)/TillyParser.c
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -c $(BUILD)/TillyParser.c -o $@
CLOSURE_MODULE = std/imperative/closure.lua
domainlets/index.json: FORCE $(DOMAINLET_SPECS) kernel-domainlets.json \
                       scripts/gen_domainlets.pl sscripts/kernel_domainlet.py
	mkdir -p domainlets
	CC="$(CC)" perl scripts/gen_domainlets.pl --source domainlet-src --output domainlets \
		--kernel-manifest kernel-domainlets.json --cephyr "$(CEPHYR)"
$(DOMAINLET_FILES): domainlets/index.json
$(BUILD)/bundle.o: $(CLOSURE_MODULE) $(MODULES) src/bundle.pl domainlets/index.json $(DOMAINLET_FILES)
	mkdir -p $(BUILD)
	perl src/bundle.pl --output $(BUILD)/bundle.cpp --domainlet-dir domainlets $(CLOSURE_MODULE) $(MODULES)
	$(CXX) $(CXXFLAGS) -c $(BUILD)/bundle.cpp -o $@
$(BUILD)/engine_source.o: src/engine.lua src/embed.pl
	mkdir -p $(BUILD)
	perl src/embed.pl tilly_engine_source src/engine.lua $(BUILD)/engine_source.cpp
	$(CXX) $(CXXFLAGS) -c $(BUILD)/engine_source.cpp -o $@
$(BUILD)/sdk-%.o: src/sdk/%.cpp src/sdk/internal.hpp src/sdk/host.hpp src/meta.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c $< -o $@
$(BUILD)/main.o: src/main.cpp src/manifest.hpp $(BUILD)/TillyAST.h $(BUILD)/preludes.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -include $(BUILD)/preludes.h -c src/main.cpp -o $@
$(BUILD)/manifest.o: src/manifest.cpp src/manifest.hpp src/meta_syntax.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CXXFLAGS) $(INC) -I$(STONE)/third_party/valijson/include -I$(STONE)/third_party/libshell/third_party/taskflow/3rd-party -std=c++20 -c src/manifest.cpp -o $@
$(BUILD)/system.o: src/system.cpp src/system.hpp src/meta.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c src/system.cpp -o $@
$(BUILD)/meta.o: src/meta.cpp src/meta.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -I$(STONE)/third_party/libshell/third_party/taskflow/3rd-party -std=c++20 -c $< -o $@
$(BUILD)/web.o: src/web.cpp src/web.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c src/web.cpp -o $@
$(BUILD)/tilly-kernels.so: src/kernel_bind.c src/kernel_inventory.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -fPIC -shared src/kernel_bind.c -o $@
$(BUILD)/tilly-kernels.sexp: src/kernel_manifest.c
	@if [ -x "$(CEPHYR)" ]; then \
	  $(CEPHYR) --emit-interface=sexp $(INC) src/kernel_manifest.c -o $@; \
	else \
	  echo "cephyr not found; skipping kernel catalogue" >&2; \
	  : > $@; \
	fi
$(BUILD)/tilly: $(BUILD)/main.o $(BUILD)/manifest.o $(BUILD)/system.o $(BUILD)/web.o $(BUILD)/meta.o $(BUILD)/parser.o $(BUILD)/ast.o $(BUILD)/bundle.o $(BUILD)/engine_source.o $(BUILD)/kernels.o $(BUILD)/sdk-value.o $(BUILD)/sdk-diagnostics.o $(BUILD)/sdk-environ.o $(BUILD)/sdk-directive.o $(BUILD)/sdk-frontend.o $(BUILD)/sdk-loader.o $(BUILD)/sdk-intrin.o $(BUILD)/sdk-kernel.o $(BUILD)/sdk-ffi.o $(BUILD)/sdk-executor.o $(BUILD)/sdk-host.o $(BUILD)/sdk-sdk.o
	$(CXX) $(LDFLAGS) -o $@ $(BUILD)/main.o $(BUILD)/manifest.o $(BUILD)/system.o $(BUILD)/web.o $(BUILD)/meta.o $(BUILD)/parser.o $(BUILD)/ast.o $(BUILD)/bundle.o $(BUILD)/engine_source.o $(BUILD)/kernels.o $(BUILD)/sdk-value.o $(BUILD)/sdk-diagnostics.o $(BUILD)/sdk-environ.o $(BUILD)/sdk-directive.o $(BUILD)/sdk-frontend.o $(BUILD)/sdk-loader.o $(BUILD)/sdk-intrin.o $(BUILD)/sdk-kernel.o $(BUILD)/sdk-ffi.o $(BUILD)/sdk-executor.o $(BUILD)/sdk-host.o $(BUILD)/sdk-sdk.o $(LDLIBS) -ldl
.PHONY: test-meta
test: test-meta
test-meta: $(BUILD)/tilly
	sh tests/meta.sh $(BUILD)/tilly .

domainlets: domainlets/index.json

.PHONY: kernel-domainlets
# C kernels declared in kernel-domainlets.json are extracted and compiled by
# sscripts/kernel_domainlet.py as part of the ordinary domainlet build.
kernel-domainlets: domainlets/index.json

sync-kernels:
	perl scripts/sync_kernels.pl --sync --verify

check-kernels:
	perl scripts/sync_kernels.pl --check

test: all
	sh tests/domainlets.sh build/tilly .
	@if [ -x "$(CEPHYR)" ]; then sh tests/kernel_domainlet.sh "$(BUILD)/tilly" "$(CEPHYR)"; fi
	sh tests/sync_kernels.sh scripts/sync_kernels.pl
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

# Optional, Linux-only isolated runtime. A static C++ toolchain is required.
.PHONY: domainlet-worker
domainlet-worker: $(BUILD)/tilly-domainlet-worker
$(BUILD)/tilly-domainlet-worker: src/domainlet_worker.cpp
	mkdir -p $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -static $< -o $@
