.POSIX:
CCAMR = ../../headstone/CCAMR
LIBDSL = ../../firestone/libdsl
PERL = perl
CXX = c++
CXXFLAGS = -O1

test:
	$(PERL) -S prove -l t

codegen:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(LIBDSL)" bridges/codegen.cpp $(LDFLAGS) -o build/neo-codegen

mull:
	mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++20 -I"$(LIBDSL)" bridges/mull.cpp $(LDFLAGS) -o build/neo-mull

native:
	mkdir -p build lib/auto/NeoTMG/Native
	$(PERL) -MExtUtils::ParseXS -e 'ExtUtils::ParseXS::process_file(filename => $$ARGV[0], output => $$ARGV[1], prototypes => 0)' bridges/native.xs build/neotmg-native.c
	`$(PERL) -MConfig -e 'print $$Config{cc}'` \
		`$(PERL) -MConfig -e 'print "@Config{qw(ccflags cccdlflags lddlflags)}"'` \
		-I"`$(PERL) -MConfig -e 'print $$Config{archlibexp}'`/CORE" -ISDK \
		$(CPPFLAGS) $(CFLAGS) build/neotmg-native.c $(LDFLAGS) -ldl \
		-o lib/auto/NeoTMG/Native/Native.`$(PERL) -MConfig -e 'print $$Config{dlext}'`

ccamr:
	$(CXX) $(CXXFLAGS) -std=c++17 -I$(CCAMR)/include bridges/ccamr.cpp -o bin/neo-ccamr

clean:
	rm -f bin/neo-ccamr build/neo-codegen build/neo-mull build/neotmg-native.c \
		lib/auto/NeoTMG/Native/Native.`$(PERL) -MConfig -e 'print $$Config{dlext}'`
