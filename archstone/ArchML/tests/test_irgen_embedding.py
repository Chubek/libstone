"""Strict-C11 compile-and-run coverage for the generated embedding facade."""

from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from archml.compiler import compile_file
from archml.irgen import generate_ir


ROOT = Path(__file__).resolve().parents[1]
RV32 = ROOT / "stdspec" / "riscv" / "rv32i.arch"
TMP_ROOT = Path("/tmp/opencode")

PROGRAM = """\
IR_PROGRAM_BEGIN("embedding-test");
IR_FUNCTION_BEGIN(main, "main", IR_TYPE_I32);
IR_PARAM(left, "left", IR_TYPE_I32);
IR_BLOCK_BEGIN(entry, "entry");
IR_LET_BEGIN(sum, IR_TYPE_I32, IR_PRIM_ADD, IR_EFFECT_NONE);
IR_ARG_VALUE(left);
IR_ARG_INT(IR_TYPE_I32, 5);
IR_LET_END();
IR_RETURN(sum);
IR_BLOCK_END();
IR_FUNCTION_END();
IR_PROGRAM_END();
"""

_ORACLE_DECLARATIONS = """\
    ArchMLOracleOptions oracle;
    char long_socket[ARCHML_ORACLE_MAX_SOCKET_PATH + 2u];
"""

_ORACLE_INITIALIZE = """\
    archml_oracle_options_init(&oracle);
    options.oracle = &oracle;
"""

_ORACLE_INVALID_TEST = """\
    archml_embed_options_init(&options);
    archml_oracle_options_init(&oracle);
    memset(long_socket, 's', sizeof long_socket - 1u);
    long_socket[sizeof long_socket - 1u] = '\\0';
    oracle.socket_path = long_socket;
    options.oracle = &oracle;
    options.stop_after = ARCHML_EMBED_STAGE_REWRITE;
    if (archml_embed_run(&options, &result) !=
            ARCHML_EMBED_STATUS_PIPELINE_ERROR ||
            !result.stage_valid ||
            result.stage != ARCHML_EMBED_STAGE_REWRITE ||
            strstr(result.diagnostic, "socket path") == NULL ||
            !bounded(&result))
        return 17;
"""

CLIENT = r"""#include "ArchMLEmbed.h"

#include <stdio.h>
#include <string.h>

static int exists(const char *path) {
    FILE *input = fopen(path, "rb");
    if (input == NULL)
        return 0;
    return fclose(input) == 0;
}

static int contains(const char *path, const char *text) {
    FILE *input = fopen(path, "rb");
    char line[1024];
    int found = 0;
    if (input == NULL)
        return 0;
    while (fgets(line, sizeof line, input) != NULL)
        if (strstr(line, text) != NULL) {
            found = 1;
            break;
        }
    if (fclose(input) != 0)
        return 0;
    return found;
}

static int bounded(const ArchMLEmbedResult *result) {
    return result != NULL &&
        result->diagnostic[ARCHML_EMBED_MAX_DIAGNOSTIC_BYTES] == '\0' &&
        strlen(result->diagnostic) <= ARCHML_EMBED_MAX_DIAGNOSTIC_BYTES;
}

int main(void) {
    ArchMLEmbedOptions options;
    ArchMLEmbedResult result;
    char long_output[2048];
@ORACLE_DECLARATIONS@

    archml_embed_options_init(&options);
    if (options.stop_after != ARCHML_EMBED_STAGE_EMIT ||
            options.rewrite != ARCHML_EMBED_REWRITE_CONVENTIONAL ||
            options.dialect != ARCHML_EMBED_DIALECT_GAS ||
            options.artifact_policy != ARCHML_EMBED_ARTIFACTS_DISCARD)
        return 1;
@ORACLE_INITIALIZE@
    options.stop_after = ARCHML_EMBED_STAGE_SCHEDULE;
    options.rewrite = ARCHML_EMBED_REWRITE_EGRAPH;
    options.artifact_policy = ARCHML_EMBED_ARTIFACTS_RETAIN;
    if (archml_embed_run(&options, &result) != ARCHML_EMBED_STATUS_OK ||
            result.pipeline_status != ARCHML_PIPELINE_STATUS_OK ||
            !result.stage_valid ||
            result.stage != ARCHML_EMBED_STAGE_SCHEDULE ||
            result.output_emitted ||
            !result.artifacts_retained ||
            !exists("Rewritten.i") || !exists("MIR.i") ||
            exists("Selected.i") ||
            !contains("Rewritten.i", "\"egraph\"") ||
            !bounded(&result))
        return 2;

    if (archml_embed_cleanup_intermediates(&result) !=
            ARCHML_EMBED_STATUS_OK ||
            exists("Rewritten.i") || exists("MIR.i") ||
            !bounded(&result))
        return 3;

    archml_embed_options_init(&options);
@ORACLE_INITIALIZE@
    options.rewrite = ARCHML_EMBED_REWRITE_EGRAPH;
    options.dialect = ARCHML_EMBED_DIALECT_SANDSTONE;
    options.output_path = "embedded.asm";
    if (archml_embed_run(&options, &result) != ARCHML_EMBED_STATUS_OK ||
            !result.output_emitted || result.artifacts_retained ||
            !exists("embedded.asm") || exists("Regallocated.i") ||
            !contains("embedded.asm", "local targets = lsandas.symas.targets") ||
            result.diagnostic[0] != '\0' || !bounded(&result))
        return 4;

    archml_embed_options_init(&options);
    options.stop_after = (ArchMLEmbedStage)99;
    if (archml_embed_run(&options, &result) !=
            ARCHML_EMBED_STATUS_INVALID_ARGUMENT ||
            result.pipeline_status !=
                ARCHML_PIPELINE_STATUS_INVALID_ARGUMENT ||
            result.stage_valid ||
            strstr(result.diagnostic, "stopping stage") == NULL ||
            !bounded(&result))
        return 5;

    archml_embed_options_init(&options);
@ORACLE_INITIALIZE@
    memset(long_output, 'x', sizeof long_output - 1u);
    long_output[sizeof long_output - 1u] = '\0';
    options.output_path = long_output;
    if (archml_embed_run(&options, &result) !=
            ARCHML_EMBED_STATUS_PIPELINE_ERROR ||
            result.pipeline_status != ARCHML_PIPELINE_STATUS_STAGE_FAILED ||
            !result.stage_valid ||
            result.stage != ARCHML_EMBED_STAGE_EMIT ||
            result.emitter_status != EMITTER_STATUS_IO_ERROR ||
            result.output_emitted || !bounded(&result))
        return 6;

@ORACLE_INVALID_TEST@
    return 0;
}
"""


class GeneratedEmbeddingTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.database = compile_file(RV32)
        cls.compilers = [
            compiler
            for compiler in ("gcc", "clang")
            if shutil.which(compiler)
        ]
        if not cls.compilers:
            raise unittest.SkipTest("GCC or Clang is required")
        TMP_ROOT.mkdir(parents=True, exist_ok=True)

    @staticmethod
    def write_files(directory: Path, files: dict[str, str]) -> None:
        for name, text in files.items():
            path = directory / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="ascii", newline="\n")

    @staticmethod
    def client(oracle_enabled: bool) -> str:
        return (
            CLIENT.replace(
                "@ORACLE_DECLARATIONS@",
                _ORACLE_DECLARATIONS if oracle_enabled else "",
            )
            .replace(
                "@ORACLE_INITIALIZE@",
                _ORACLE_INITIALIZE if oracle_enabled else "",
            )
            .replace(
                "@ORACLE_INVALID_TEST@",
                _ORACLE_INVALID_TEST if oracle_enabled else "",
            )
        )

    def test_generated_headers_expand_oracle_surface_conditionally(self):
        disabled = generate_ir(
            "anf", [self.database], options={"oracle": False}
        )
        enabled = generate_ir(
            "anf", [self.database], options={"oracle": True}
        )
        self.assertTrue({"ArchMLEmbed.h", "ArchMLEmbed.c"} <= disabled.keys())
        self.assertNotIn("Oracle.c", disabled)
        self.assertNotIn("Oracle.h", disabled)
        for name, text in disabled.items():
            self.assertNotIn("@ORACLE_", text, name)
            self.assertNotIn('"Oracle.h"', text, name)
            self.assertNotIn("ArchMLOracle", text, name)
            self.assertNotIn("archml_oracle_", text, name)
        self.assertNotIn("ArchMLOracle", disabled["Emitter.h"])
        self.assertNotIn("ArchMLOracle", disabled["ArchMLEmbed.h"])

        self.assertIn('#include "Oracle.h"', enabled["Emitter.h"])
        self.assertIn(
            "const ArchMLOracleOptions *oracle;", enabled["Emitter.h"]
        )
        self.assertIn(
            "const ArchMLOracleOptions *oracle;", enabled["ArchMLEmbed.h"]
        )
        self.assertNotIn("@ORACLE_OPTION_FIELD@", enabled["Emitter.h"])
        self.assertNotIn("getenv(", enabled["ArchMLEmbed.c"])
        self.assertNotIn("getenv(", enabled["Emitter.c"])
        self.assertNotIn("Driver", enabled["ArchMLEmbed.c"])

    def test_c11_embedding_client_runs_without_driver_for_both_variants(self):
        for oracle_enabled in (False, True):
            generated = generate_ir(
                "anf",
                [self.database],
                options={"oracle": oracle_enabled},
            )
            with tempfile.TemporaryDirectory(
                dir=TMP_ROOT,
                prefix=(
                    "archml-embed-oracle-"
                    if oracle_enabled
                    else "archml-embed-no-oracle-"
                ),
            ) as raw:
                directory = Path(raw)
                self.write_files(directory, generated)
                (directory / "Program.i").write_text(
                    PROGRAM, encoding="ascii", newline="\n"
                )
                (directory / "embed-client.c").write_text(
                    self.client(oracle_enabled),
                    encoding="ascii",
                    newline="\n",
                )
                # The facade must have no unresolved dependency on Driver.c.
                (directory / "Driver.c").unlink()
                sources = ["IR.c", "Graphs.c"]
                if oracle_enabled:
                    sources.append("Oracle.c")
                sources.extend(
                    (
                        "Rewrite.c",
                        "ISel.c",
                        "Pipeline.c",
                        "ISched.c",
                        "Regalloc.c",
                        "Emitter.c",
                        "ArchMLEmbed.c",
                        "embed-client.c",
                    )
                )
                for compiler in self.compilers:
                    with self.subTest(
                        oracle=oracle_enabled, compiler=compiler
                    ):
                        executable = directory / f"embed-{compiler}"
                        subprocess.run(
                            [
                                compiler,
                                "-std=c11",
                                "-pedantic-errors",
                                "-Wall",
                                "-Wextra",
                                "-Werror",
                                '-DARCHML_IR_PROGRAM_FILE="Program.i"',
                                "-DARCHML_ISEL_NO_MAIN",
                                "-DARCHML_REGALLOC_NO_MAIN",
                                "-I.",
                                *sources,
                                "-o",
                                executable.name,
                            ],
                            cwd=directory,
                            check=True,
                            capture_output=True,
                            text=True,
                        )
                        environment = os.environ.copy()
                        # A hostile convenience variable must not configure the
                        # embedding API; only options.oracle may do so.
                        environment["ARCHML_ORACLE_SOCKET"] = str(
                            directory / "must-not-be-used.sock"
                        )
                        completed = subprocess.run(
                            [str(executable)],
                            cwd=directory,
                            env=environment,
                            check=False,
                            capture_output=True,
                            text=True,
                            timeout=30,
                        )
                        self.assertEqual(
                            completed.returncode,
                            0,
                            completed.stdout + completed.stderr,
                        )
                        self.assertEqual(completed.stdout, "")
                        self.assertEqual(completed.stderr, "")


if __name__ == "__main__":
    unittest.main()
