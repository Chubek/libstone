STONE = ../..
BUILD = build
TILLY_PRELUDES = Proc,Env,Type,Expr,SExpr,booleans,string,integer
CC = cc
CXX = c++
INC = -I$(BUILD) -I$(STONE)/headstone/CCAMR/include -I$(STONE)/millstone/kernels
ASDL = $(STONE)/cornerstone/ASDL/scripts/asdl.pl
AUROCKS = $(STONE)/cornerstone/Aurocks/scripts/aurocks.pl
MODULES = symbols/booleans.lua symbols/integer.lua symbols/string.lua std/parsers/peg.lua std/ir/markup.lua std/io/file.lua std/imperative/proc.lua std/expr/arithmetic.lua std/data/sexpr.lua std/system/core.lua std/system/process.lua std/system/fd.lua std/types/core.lua std/system/env.lua std/system/dynamic.lua std/web/http.lua std/web/html.lua std/web/json.lua src/pass.lua schemas/CLISpecs.schema.json@v1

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
$(BUILD)/kernels.o: src/kernels.c $(BUILD)/TillyAST.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(INC) -std=c11 -c src/kernels.c -o $@
$(BUILD)/main.o: $(BUILD)/preludes.h src/main.cpp src/system.hpp src/web.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -include $(BUILD)/preludes.h -c src/main.cpp -o $@
$(BUILD)/bundle.o: $(MODULES) src/bundle.pl
	mkdir -p $(BUILD)
	perl src/bundle.pl --output $(BUILD)/bundle.cpp $(MODULES)
	$(CXX) $(CXXFLAGS) -c $(BUILD)/bundle.cpp -o $@
$(BUILD)/system.o: src/system.cpp src/system.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c src/system.cpp -o $@
$(BUILD)/web.o: src/web.cpp src/web.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(INC) -std=c++20 -c src/web.cpp -o $@
$(BUILD)/tilly: $(BUILD)/main.o $(BUILD)/manifest.o $(BUILD)/system.o $(BUILD)/web.o $(BUILD)/parser.o $(BUILD)/ast.o $(BUILD)/kernels.o $(BUILD)/bundle.o
	$(CXX) $(LDFLAGS) -o $@ $(BUILD)/main.o $(BUILD)/manifest.o $(BUILD)/system.o $(BUILD)/web.o $(BUILD)/parser.o $(BUILD)/ast.o $(BUILD)/kernels.o $(BUILD)/bundle.o $(LDLIBS) -ldl
test: all
	sh tests/run.sh $(BUILD)/tilly .
	python3 tests/web.py $(BUILD)/tilly .

$(BUILD)/manifest.o: src/manifest.cpp src/manifest.hpp $(BUILD)/TillyAST.h
	$(CXX) $(CXXFLAGS) $(INC) -I$(STONE)/third_party/valijson/include -I$(STONE)/third_party/libshell/third_party/taskflow/3rd-party -std=c++20 -c src/manifest.cpp -o $@

.PHONY: FORCE
$(BUILD)/preludes.h: FORCE
	mkdir -p $(BUILD)
	printf '#define TILLY_PRELUDES "%s"\n' '$(TILLY_PRELUDES)' > $@.tmp
	cmp -s $@ $@.tmp || cp $@.tmp $@
	rm -f $@.tmp
