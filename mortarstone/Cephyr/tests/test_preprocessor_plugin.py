#!/usr/bin/env python3
"""Exercise CephyrPP's installed-style native plugin entry point."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile


VALID = """\
#include "cephyrpp_plugin.h"
#include <stdio.h>

static int init(void) { fputs("plugin init\\n", stderr); return 0; }
static void shutdown(void) { fputs("plugin shutdown\\n", stderr); }

static int handle(cephyrpp_lexer_state_t *ls, cephyrpp_hash_t *ht, const char *name) {
    (void)ht;
    (void)name;
    return cephyrpp_plugin_emit_text(ls, "int plugin_output = 42;\\n");
}

static const char *pragmas[] = {"test_plugin"};
static cephyrpp_plugin_pragma_handler_t handlers[] = {handle};
static const cephyrpp_plugin_desc_t descriptor = {
    .info = {.name = "test"},
    .pragma_count = 1,
    .pragma_names = pragmas,
    .pragma_handlers = handlers,
    .init = init,
    .shutdown = shutdown,
};

CEPHYRPP_PLUGIN_EXPORT const cephyrpp_plugin_desc_t *CEPHYRPP_PLUGIN_CALL
cephyrpp_plugin_get_desc(void) { return &descriptor; }
"""

INVALID = """\
#include <stdio.h>
int cephyrpp_plugin_get_desc;
__attribute__((constructor))
static void should_not_run(void) { fputs("invalid plugin was opened\\n", stderr); }
"""


def main():
    preprocessor, cc, include = sys.argv[1:]
    scratch = Path("/tmp/opencode")
    with tempfile.TemporaryDirectory(dir=scratch if scratch.is_dir() else None) as directory:
        root = Path(directory)
        input_path = root / "input.c"
        input_path.write_text("#pragma test_plugin\n", encoding="ascii")
        for name, source in (("bad", INVALID), ("valid", VALID)):
            path = root / f"{name}.c"
            path.write_text(source, encoding="ascii")
            subprocess.run(
                [cc, "-shared", "-fPIC", "-I", include, path, "-o", root / f"{name}.so"],
                check=True, timeout=30,
            )
        result = subprocess.run(
            [preprocessor, "--plugin-dir", root, input_path],
            env={**os.environ, "LC_ALL": "C"}, capture_output=True, text=True, timeout=30,
        )
        assert result.returncode == 0, result.stderr
        assert "int plugin_output = 42;" in result.stdout, result
        assert "cephyrpp_plugin_get_desc is not an exported function" in result.stderr, result
        assert "invalid plugin was opened" not in result.stderr, result
        assert result.stderr.endswith("plugin init\nplugin shutdown\n"), result


if __name__ == "__main__":
    main()
