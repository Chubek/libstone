.DEFAULT_GOAL := all
CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Wpedantic -Werror -O2
CPPFLAGS ?= -Ikernels
LDLIBS ?= -lm
TESTS := $(patsubst tests/%.c,build/%,$(wildcard tests/test-*.c)) build/cdd-test
TESTS += $(patsubst tests/%.c,build/%,$(wildcard tests/media-*-test.c)) build/media-link
# These fixtures need additional TUs, arguments, or a private Xvfb.
TESTS := $(filter-out build/test-notebook-headless build/test-wl-headless-private build/test-x11-nested-live,$(TESTS))
HEADERS := $(wildcard kernels/*.h kernels/detail/*.h kernels/data/*.inc)
TEST_FIXTURES := $(wildcard tests/fixtures/*.h)
EXAMPLES := $(patsubst examples/%.c,build/%,$(wildcard examples/mulib-*.c)) build/fontshape-native build/docir-publication
EXAMPLES += build/cdd-pipeline
EXAMPLES += build/media-pipeline
EXAMPLES += build/kernel-substrates
.PHONY: all check check-shell check-examples demo formats docir-formats clean
.PHONY: muw3 check-muw3 check-muw3lib check-tls
.PHONY: check-openai check-markup check-api-kernels check-mcp
.PHONY: check-web-primitives check-scrape-kit
.PHONY: check-graphics check-vulkan check-raytracing check-minimpeg-video check-notebook-desktop
.PHONY: check-notebook-headless check-wl-headless-private check-x11-nested
.PHONY: check-media
check-media: build/media-link build/media-pipeline
	./build/media-link
.PHONY: check-elvi-script
ELVI_SCRIPT_TESTS := build/test-elvi-script-transport build/test-elvi-script-logic build/test-elvi-script
build/test-elvi-script build/test-elvi-script-logic: LDLIBS += -pthread -ldl
build/elvi-script-receiver: examples/elvi-script-receiver.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
check-elvi-script: $(ELVI_SCRIPT_TESTS) build/elvi-script-receiver build/test_elvi_script_named_ipc
	./build/test-elvi-script-transport
	./build/test-elvi-script-logic
	./build/test-elvi-script . ./build/elvi-script-receiver
	./build/test_elvi_script_named_ipc
build/test_elvi_script_named_ipc: tests/test_elvi_script_named_ipc.c examples/elvi-script-named-ipc.h $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
.PHONY: check-harness-kernels
HARNESS_CPPFLAGS := -D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L
HARNESS_TESTS := build/harness-test_harness build/harness-test_rollback build/harness-fuzz_unidiff build/harness-test_process_start
ifeq ($(shell uname -s),Linux)
check: check-harness-kernels
endif
check-harness-kernels: $(HARNESS_TESTS) build/harness-consumer
	@set -eu; for t in $^; do ./$$t; done
build/harness-implementation.o: tests/harness-kernels/implementation.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(HARNESS_CPPFLAGS) $(CFLAGS) -c $< -o $@
build/harness-test_rollback: LDFLAGS += -Wl,--wrap=renameat,--wrap=fsync
build/harness-test_process_start: LDFLAGS += -Wl,--wrap=execvp
$(HARNESS_TESTS): build/harness-%: tests/harness-kernels/%.c build/harness-implementation.o | build
	$(CC) $(CPPFLAGS) $(HARNESS_CPPFLAGS) $(CFLAGS) $^ $(LDFLAGS) $(LDLIBS) -o $@
build/harness-consumer: tests/harness-kernels/consumer.cpp build/harness-implementation.o $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -Wpedantic -Werror $(filter %.cpp %.o,$^) $(LDFLAGS) $(LDLIBS) -o $@
.PHONY: check-capasm check-finpred check-imtui check-termscript check-termdb check-ssh check-ssh-openssh
IMTUI_TESTS = $(patsubst tests/%.c,build/%,$(wildcard tests/test_imtui_*.c))
TERMSCRIPT_TESTS = $(patsubst tests/%.c,build/%,$(wildcard tests/test_termscript_*.c))
check-imtui: build/imtui-headless build/imtui-composites $(IMTUI_TESTS)
	@set -eu; for t in $^; do ./$$t; done
check-termscript: build/termscript build/termscript-support build/test_termdb $(TERMSCRIPT_TESTS)
	@set -eu; for t in $(filter-out build/termscript,$^); do ./$$t; done
	python3 tests/test_termscript_cli.py --runner build/termscript --termdb-test build/test_termdb --compiler-test build/test_termscript_compiler --cc "$(CC)"
	python3 tests/test_termscript_capasm_tools.py --runner build/termscript
check-capasm: build/test_xmacir build/test_capasm build/capasm-example
	./build/test_xmacir
	./build/test_capasm
	python3 tests/test_capasm_portable.py --cc "$(CC)" --example build/capasm-example
	python3 tests/test_xmacir_trs.py
build/test_xmacir build/test_capasm: build/%: tests/%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/capasm-example: examples/modules/capasm.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
check-finpred: build/hospitality_demo build/finpred_market
	./build/hospitality_demo
	./build/finpred_market
	MULIB_ROOT="$(CURDIR)" CC="$(CC)" CXX="$(CXX)" sh tests/finpred-tests/run.sh
build/hospitality_demo build/finpred_market: build/%: examples/%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
check-termdb: build/test_termdb
	./$<
build/imtui-headless build/imtui-composites: build/imtui-%: examples/imtui/%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -pthread -ldl -o $@
build/imtui-terminal: examples/imtui/terminal.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/termscript-support: examples/termscript/support.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/termscript: library/termscript/main.c $(wildcard library/termscript/*.h) $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/test_termdb: tests/test_termdb.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/test_imtui_%: tests/test_imtui_%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -pthread -ldl -o $@
build/test_termscript_%: tests/test_termscript_%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -pthread -ldl -o $@
SSH_LDLIBS ?= -lcrypto
SSH_TESTS = $(patsubst tests/%.c,build/%,$(wildcard tests/test_ssh_*.c))
SSH_TEST_OBJECTS := $(addprefix build/ssh-test-,$(addsuffix .o,wire crypto session))
check-ssh: build/test_protocol_extensions build/ssh-kernels build/ssh-connection $(SSH_TESTS)
	@set -eu; for t in $^; do ./$$t; done
check-ssh-openssh: build/ssh-interop
	@status=0; python3 tests/ssh/openssh.py $< || status=$$?; test "$$status" -eq 0 || test "$$status" -eq 77
build/test_protocol_extensions: tests/test_protocol_extensions.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -pthread -ldl -o $@
build/ssh-test-%.o: tests/ssh/%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
build/test_ssh_%: tests/test_ssh_%.c $(SSH_TEST_OBJECTS) $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(SSH_TEST_OBJECTS) $(LDLIBS) $(SSH_LDLIBS) -o $@
build/ssh-interop: tests/ssh/interop.c $(SSH_TEST_OBJECTS) $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(SSH_TEST_OBJECTS) $(LDLIBS) $(SSH_LDLIBS) -o $@
build/ssh-kernels build/ssh-connection: build/ssh-%: examples/ssh/%.c examples/ssh/implementation.h $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) $(SSH_LDLIBS) -o $@
WEB_PRIMITIVES_TESTS := pricing extraction browser css alloc hostile
TESTS += $(addprefix build/test_web_,$(WEB_PRIMITIVES_TESTS))
build/test_web_%: tests/test_web_%.c $(HEADERS) $(TEST_FIXTURES) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
check-web-primitives: $(addprefix build/test_web_,$(WEB_PRIMITIVES_TESTS))
	@set -eu; for name in $(WEB_PRIMITIVES_TESTS); do ./build/test_web_$$name; done
	python3 tests/test_money_reference.py --cc "$(CC)"
	@echo "All 6 web/pricing primitive suites passed."
check-scrape-kit:
	CC="$(CC)" CXX="$(CXX)" sh tests/run-scrape-kit.sh
check-openai: build/test-openai build/test-openai-alloc build/test-http-stream build/test-sse build/test-multipart
	./build/test-openai
	./build/test-openai-alloc
	./build/test-http-stream
	./build/test-sse
	./build/test-multipart
	python3 tests/test_openai_integration.py --cc "$(CC)"
check-markup:
	CC="$(CC)" sh tests/run-markup.sh
check-api-kernels:
	CC="$(CC)" CXX="$(CXX)" sh tests/run-api-kernels.sh
check-mcp:
	CC="$(CC)" CXX="$(CXX)" sh tests/run-mcp.sh
.PHONY: check-canvas
build/test-canvas: LDLIBS += -ldl
check-canvas: build/test-canvas build/mulib-canvas
	./build/test-canvas
	./build/mulib-canvas > build/canvas.ppm

check-graphics:
	CC="$(CC)" CXX="$(CXX)" sh tests/run-graphics.sh
VULKAN_CPPFLAGS ?= $(shell pkg-config --cflags vulkan 2>/dev/null)
check-vulkan: build/vulkan-device
	@status=0; ./build/vulkan-device || status=$$?; test "$$status" -eq 0 || test "$$status" -eq 77
build/vulkan-device: tests/graphics/vulkan-device.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(VULKAN_CPPFLAGS) $(CFLAGS) -DMULIB_GLX_VULKAN_ENABLE $< $(LDLIBS) -ldl -o $@
check-raytracing:
	CC="$(CC)" sh tests/run-raytracing.sh
MINIMPEG_CPPFLAGS ?= $(shell pkg-config --cflags libavcodec libavutil)
MINIMPEG_LDLIBS ?= $(shell pkg-config --libs libavcodec libavutil)
check-minimpeg-video: build/minimpeg-disabled build/minimpeg-video
	./build/minimpeg-disabled
	./build/minimpeg-video
	@if command -v mpeg2enc >/dev/null && command -v mpeg2dec >/dev/null; then \
		python3 tests/check-minimpeg-video.py --codec ./build/minimpeg-video; \
	else \
		printf '%s\n' 'SKIP: independent MPEG-1 oracle requires mpeg2enc and mpeg2dec'; \
	fi
build/minimpeg-disabled: tests/minimpeg-video.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/minimpeg-video: tests/minimpeg-video.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(MINIMPEG_CPPFLAGS) $(CFLAGS) -DMULIB_MINIMPEG_USE_LIBAVCODEC $< $(LDLIBS) $(MINIMPEG_LDLIBS) -o $@
check-notebook-desktop:
	python3 tests/run-notebook-desktop-headers.py
check-notebook-headless:
	CC="$(CC)" sh tests/run-notebook-headless.sh
check-wl-headless-private: build/test-wl-headless-private
	./build/test-wl-headless-private
check-x11-nested:
	CC="$(CC)" sh tests/run-x11-nested.sh
build/test-wl-headless-private: tests/test-wl-headless-private.c examples/wl-headless-private.c examples/wl-headless-private.h $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -D_GNU_SOURCE $(filter %.c,$^) $(LDLIBS) -ldl -o $@
build/test-x11-nested-wire: CFLAGS += -D_POSIX_C_SOURCE=200809L
build/test-gfx-%: CFLAGS += -D_POSIX_C_SOURCE=200809L -Wno-misleading-indentation
build/test-gfx-%: LDLIBS += -ldl -pthread
build/test-gfx-%: tests/test-gfx-%.c $(HEADERS) $(TEST_FIXTURES) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@
build/test-gfx-input: tests/gfx-input-tu.c tests/gfx-input-unix.c tests/gfx-input-evdev.c
build/test-gfx-retgtk-core: tests/gfx-retgtk-core-types-a.c tests/gfx-retgtk-core-types-b.c
build/test-gfx-retgtk-model-layout: tests/gfx-retgtk-model-layout-peer.c
muw3: build/muw3 build/microchand
build/microchan-runtime.o: library/microchan/runtime.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
build/lmuw3-runtime.o: library/lmuw3/runtime.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
build/muw3: library/lmuw3/main.c build/lmuw3-runtime.o build/microchan-runtime.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ -pthread -lm -ldl -o $@
build/microchand: library/microchan/main.c build/lmuw3-runtime.o build/microchan-runtime.o
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ -pthread -lm -ldl -o $@
check-muw3: muw3 build/test-muw3 build/test-microchan build/test-muw3-mune
	./build/test-muw3
	./build/test-microchan
	./build/test-muw3-mune
	python3 tests/test_muw3_integration.py --muw3 build/muw3 --microchand build/microchand
check-muw3lib: build/muw3
	@set -eu; for suite in mock core protocols services; do \
		./build/muw3 --weblet "library/muw3lib/tests/$$suite.lua"; \
	done
	python3 library/muw3lib/tests/loopback.py --muw3 build/muw3
check-tls: muw3 build/test-tls-crypto build/test-signature build/test-x509 build/test-tls
	./build/test-tls-crypto
	./build/test-signature
	./build/test-x509
	./build/test-tls
	python3 tests/test_tls_integration.py --muw3 build/muw3 --x509 build/test-x509 --signature build/test-signature
build/test-muw3-mune: LDLIBS += -pthread -ldl
build/test-opencode-client: LDLIBS += -pthread -ldl
build/test-api-%-impl.o: tests/api-kernels/%.c $(HEADERS) $(TEST_FIXTURES) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
build/test-api-json-http build/test-api-sse-client build/test-api-websocket: build/%: tests/%.c build/test-api-implementation-impl.o build/test-api-dependencies-impl.o | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $^ $(LDLIBS) -pthread -ldl -o $@
all: check
check-shell:
	CC="$(CC)" sh tests/run_tests.sh
build:
	mkdir -p build
build/test-%: tests/test-%.c $(HEADERS) $(TEST_FIXTURES) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/cdd-test: tests/cdd-test.c tests/cdd-implementation.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@
build/media-%: tests/media-%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/media-link: tests/media-link-a.c tests/media-link-b.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) $(LDLIBS) -o $@
build/media-pipeline: examples/media-pipeline.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/kernel-substrates: examples/kernel-substrates.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
check: $(TESTS)
	@set -eu; for t in $(TESTS); do ./$$t; done
	@echo "All $(words $(TESTS)) C11 API tests passed."
build/mulib-%: examples/mulib-%.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
check-examples: $(EXAMPLES)
	@set -eu; for e in $(EXAMPLES); do ./$$e; done
	@echo "All $(words $(EXAMPLES)) publishing examples passed."
build/fontshape-native: examples/fontshape-native.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< -o $@
build/docir-publication: examples/docir-publication.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/cdd-pipeline: examples/cdd-pipeline.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
docir-formats: build/docir-publication
	mkdir -p build/docir-fixtures
	./build/docir-publication build/docir-fixtures
	python3 tests/verify-docir-publication.py build/docir-fixtures
build/publish-example: examples/build-publication.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
demo: build/publish-example
	@echo "Use: mkdir -p /tmp/mulib-published && ./build/publish-example /tmp/mulib-published"
formats: build/publish-example
	mkdir -p build/fixtures
	./build/publish-example build/fixtures
	python3 tests/verify-formats.py build/fixtures
clean:
	rm -rf build

PRETTY_DIR ?= build/prettyprint
PYTHON ?= python3
.PHONY: prettyprint check-prettyprint
prettyprint: $(PRETTY_DIR)/prettyprint-demo
$(PRETTY_DIR):
	mkdir -p "$@"
$(PRETTY_DIR)/prettyprint-demo: examples/prettyprint-demo.c
$(PRETTY_DIR)/test_prettydoc: tests/test_prettydoc.c tests/prettyprint-implementation.c
$(PRETTY_DIR)/test_prettydoc: private PRETTY_TEST_FLAGS := -UNDEBUG -DPRETTYPRINT_TEST_SEPARATE
$(PRETTY_DIR)/prettyprint-demo $(PRETTY_DIR)/test_prettydoc: $(HEADERS) | $(PRETTY_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -Ikernels $(PRETTY_TEST_FLAGS) $(filter %.c,$^) $(LDFLAGS) $(LDLIBS) -lm -ldl -o "$@"
check-prettyprint: prettyprint $(PRETTY_DIR)/test_prettydoc
	"$(PRETTY_DIR)/test_prettydoc"
	"$(PRETTY_DIR)/prettyprint-demo" > "$(PRETTY_DIR)/demo.out"

.PHONY: check-boot-tools check-boot-linux
check-boot-tools: build/test-boot-tools
	./build/test-boot-tools

UV_LIBS ?= -luv
check-boot-linux: check-boot-tools build/boot-tools-linux
	./build/boot-tools-linux
build/boot-tools-linux: tests/boot-tools-linux.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(UV_CFLAGS) $(CFLAGS) $< $(LDFLAGS) $(UV_LIBS) -pthread -ldl -o $@
build/mkinitramfs: examples/mkinitramfs.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@

# Native Git storage and protocol kernels. Git is the test oracle only.
.PHONY: check-gitkat
check: check-gitkat
check-gitkat: build/test_gitkat_kernels
	sh tests/test_gitkat_interop.sh ./build/test_gitkat_kernels
build/test_gitkat_kernels: tests/test_gitkat_kernels.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@

.PHONY: check-proxy check-proxy-live
check-proxy: build/test-proxy-linux build/mulib-proxy-local build/mulib-proxy-plan build/proxy-live
	./build/test-proxy-linux
	./build/mulib-proxy-local
	./build/mulib-proxy-plan

build/proxy-live: tests/proxy-live.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@

check-proxy-live: build/proxy-live
	./build/proxy-live

.PHONY: check-binary-toolchain
check-binary-toolchain: build/test-binary-toolchain build/mulib-binary-toolchain
	./build/test-binary-toolchain
	./build/mulib-binary-toolchain

.PHONY: check-assembler-linker-loader check-elf-loader-native
check-binary-toolchain: check-assembler-linker-loader
check-assembler-linker-loader: build/test-assembler-linker-loader build/mulib-assembler-linker-loader
	./build/test-assembler-linker-loader
	./build/mulib-assembler-linker-loader
ifeq ($(shell uname -s),Linux)
check-assembler-linker-loader: check-elf-loader-native
check-elf-loader-native: build/elf-loader-interop build/assembler-loader-fixture.so
	./build/elf-loader-interop ./build/assembler-loader-fixture.so
ifeq ($(shell uname -m),x86_64)
check-elf-loader-native: check-elf-exec-native
.PHONY: check-elf-exec-native
check-elf-exec-native: build/elfexecwrite
	./build/elfexecwrite ./build/stone-elf-fixture
	chmod +x ./build/stone-elf-fixture
	@status=0; ./build/stone-elf-fixture || status=$$?; test "$$status" -eq 42
endif
build/elf-loader-interop: tests/elf-loader-interop.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDFLAGS) $(LDLIBS) -o $@
build/assembler-loader-fixture.so: tests/fixtures/assembler-loader-fixture.c | build
	$(CC) $(CFLAGS) -fPIC -shared -Wl,--hash-style=both $< -o $@
build/elfexecwrite: examples/elfexecwrite.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDFLAGS) $(LDLIBS) -o $@
endif

# Focused exchange-format gate; independent of the full monorepo build.
EXCHANGE_TESTS = build/test-exchange-core build/test-exchange-binary \
  build/test-exchange-binary-formats build/test-exchange-schema-wire \
  build/test-exchange-idl-json-schema build/test-exchange-idl-record-schemas \
  build/test-exchange-idl-fuzz build/test-data-literal \
  build/test-data-exchange-text build/test-data-exchange-envelopes build/exchange-containers
.PHONY: check-exchange check-exchange-xml check-exchange-openssl check-exchange-containers-native
check-exchange: $(EXCHANGE_TESTS) build/mulib-data-exchange build/exchange-cxx-consumer
	@set -eu; for t in $^; do ./$$t; done
	$(CC) $(CPPFLAGS) $(CFLAGS) -fsyntax-only tests/exchange-headers.c
	$(CXX) $(CPPFLAGS) -std=c++17 -Wall -Wextra -Wpedantic -Werror -x c++ -fsyntax-only tests/exchange-headers.c
build/exchange-containers: tests/exchange/containers.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LDLIBS) -o $@
build/exchange-cxx-implementation.o: tests/exchange-cxx-implementation.c $(HEADERS) | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@
build/exchange-cxx-consumer: tests/exchange-cxx-consumer.cpp build/exchange-cxx-implementation.o $(HEADERS) | build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -Wpedantic -Werror $(filter %.cpp %.o,$^) $(LDLIBS) -o $@
check-exchange-xml: | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $$(pkg-config --cflags libxml-2.0) tests/exchange-xmlschema-native-test.c $$(pkg-config --libs libxml-2.0) -o build/exchange-xmlschema-native-test
	./build/exchange-xmlschema-native-test
check-exchange-openssl: | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -DMULIB_TEST_COSE_OPENSSL $$(pkg-config --cflags openssl) tests/test-data-exchange-envelopes.c $$(pkg-config --libs openssl) $(LDLIBS) -o build/exchange-envelope-openssl
	./build/exchange-envelope-openssl
EXCHANGE_HDF5_PC ?= $(shell pkg-config --exists hdf5 && echo hdf5 || echo hdf5-serial)
check-exchange-containers-native: | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $$(pkg-config --cflags $(EXCHANGE_HDF5_PC) netcdf) tests/exchange/containers-native.c $$(pkg-config --libs $(EXCHANGE_HDF5_PC) netcdf) $(LDLIBS) -o build/exchange-containers-native
	@set -eu; d=$$(mktemp -d); trap 'rm -rf "$$d"' EXIT HUP INT TERM; ./build/exchange-containers-native "$$d"

# RemoteCC kernel integration (POSIX host, native C compiler).
.PHONY: check-remotecc-kernels
build/test-remotecc-kernels build/mulib-remotecc: LDLIBS += -pthread
check-remotecc-kernels: build/test-remotecc-kernels build/mulib-remotecc
	./build/test-remotecc-kernels
	./build/mulib-remotecc
	CC="$(CC)" CXX="$(CXX)" sh tests/check-remotecc-link.sh
