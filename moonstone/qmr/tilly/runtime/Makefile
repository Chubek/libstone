CC = cc
CFLAGS = -O2
CPPFLAGS =
BUILD_DIR = build
MILLSTONE_KERNELS = ../../../../millstone/kernels
LDLIBS = -lm -pthread -ldl
RUNNER = $(BUILD_DIR)/qmr-mune-runner

.PHONY: all check clean
all: $(RUNNER)

$(RUNNER): mune_runner.c $(MILLSTONE_KERNELS)/mulib-mune.h
	mkdir -p "$(BUILD_DIR)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -I"$(MILLSTONE_KERNELS)" -MMD -MP -MF "$(BUILD_DIR)/mune_runner.d" -o "$@" mune_runner.c $(LDFLAGS) $(LDLIBS)

-include $(BUILD_DIR)/mune_runner.d

check: $(RUNNER)
	sh test_runner.sh "$(RUNNER)"

clean:
	rm -f "$(RUNNER)" "$(BUILD_DIR)/mune_runner.d"
