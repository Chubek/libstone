TILLY = tilly
PYTHON = python3
MUNE_RUNNER = $(CURDIR)/runtime/build/qmr-mune-runner
NATIVE_QMR =

.PHONY: all check
all:
	$(MAKE) -C runtime

check: all
	$(MAKE) -C runtime check
	QMR_TILLY="$(TILLY)" QMR_MUNE_RUNNER="$(MUNE_RUNNER)" \
	  $(PYTHON) tests/integration.py $(if $(NATIVE_QMR),"$(NATIVE_QMR)")
