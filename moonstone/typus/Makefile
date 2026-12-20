.POSIX:
PREFIX = /usr/local
PYTHON = python3

all: check

check:
	@set -e; for file in examples/*.typ; do $(PYTHON) typus check "$$file"; done

test:
	$(PYTHON) tests/test_typus.py -v
	$(MAKE) test-integration

test-integration:
	$(PYTHON) tests/test_typus_smt.py -v
	$(PYTHON) tests/test_typemap.py -v
	$(PYTHON) tests/test_typed_ir.py -v
	$(PYTHON) tests/test_lua_integration.py -v
	$(PYTHON) sdk/test_typus_sdk.py -v
	$(PYTHON) tests/test_embed.py -v
	$(PYTHON) bindings/test_bridge.py -v
	@if command -v lua >/dev/null 2>&1; then lua tests/test_lua.lua; else echo "Lua tests skipped: lua unavailable"; fi

embed:
	$(MAKE) -C embed all

test-embed:
	$(MAKE) -C embed test

install-embed: install
	$(MAKE) -C embed install PREFIX="$(PREFIX)" DESTDIR="$(DESTDIR)"

install:
	mkdir -p "$(DESTDIR)$(PREFIX)/bin"
	cp typus "$(DESTDIR)$(PREFIX)/bin/typus"
	cp typed_ir.py typus_smt.py typus_typemap.py "$(DESTDIR)$(PREFIX)/bin/"
	mkdir -p "$(DESTDIR)$(PREFIX)/share/typus/xbind"
	cp ../../tourchstone/xbind/typedefs/Lua-Default.sexpr ../../tourchstone/xbind/typedefs/Python-Default.sexpr ../../tourchstone/xbind/typedefs/Ruby-Default.sexpr "$(DESTDIR)$(PREFIX)/share/typus/xbind/"
	cp ../../headstone/SMTLIB2/bindings/python/smtlib2.py "$(DESTDIR)$(PREFIX)/share/typus/"
	chmod 755 "$(DESTDIR)$(PREFIX)/bin/typus"
	mkdir -p "$(DESTDIR)$(PREFIX)/share/typus/sdk"
	cp typus typus_embed.py typed_ir.py typus_smt.py typus_typemap.py sdk/typus_sdk.py "$(DESTDIR)$(PREFIX)/share/typus/sdk/"

.PHONY: all check test test-integration install embed test-embed install-embed
