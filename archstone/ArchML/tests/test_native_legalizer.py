"""Strict-C11 unit coverage for native MIR operation legality."""

import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
import unittest


NATIVE = Path(__file__).resolve().parents[2] / "ArchBE" / "archbe" / "irgen" / "native"

CLIENT = r"""
#include "NativeInternal.h"

#include <assert.h>

#define CHECK(inst, status) check((inst), ARCHML_BACKEND_##status)

enum { I64, PTR, FUNC_PTR, VOID };

static const ArchMLMIRType types[] = {
    ARCHML_MIR_I64, ARCHML_MIR_PTR, ARCHML_MIR_FUNC_PTR, ARCHML_MIR_VOID
};
static const ArchMLMIRFunction fn = {
    .types = types, .value_count = sizeof types / sizeof *types, .local_count = 2
};
static const ArchMLValue args[] = {I64, PTR};

int an_error(ANContext *ctx, ArchMLBackendStatus status, const char *message)
{
    assert(ctx->stage == ARCHML_BACKEND_VERIFY && message && message[0]);
    ctx->diag->status = status;
    return 0;
}

static void check(ArchMLMIRInst inst, ArchMLBackendStatus expected)
{
    ArchMLBackendDiagnostic diag = {0};
    ANContext ctx = {.diag = &diag, .stage = ARCHML_BACKEND_VERIFY};
    assert(!!an_legal(&ctx, &fn, &inst) == (expected == ARCHML_BACKEND_OK));
    assert(diag.status == expected);
}

static ArchMLMIRInst inst(ArchMLMIROpcode op, ArchMLValue dst, ArchMLValue a, ArchMLValue b)
{
    return (ArchMLMIRInst){.op = op, .dst = dst, .a = a, .b = b};
}

int main(void)
{
    const ArchMLValue none = ARCHML_MIR_NONE;
    const ArchMLMIROpcode integer_ops[] = {
        ARCHML_MIR_ADD, ARCHML_MIR_SUB, ARCHML_MIR_MUL,
        ARCHML_MIR_DIV_S, ARCHML_MIR_REM_S, ARCHML_MIR_DIV_U, ARCHML_MIR_REM_U,
        ARCHML_MIR_AND, ARCHML_MIR_OR, ARCHML_MIR_XOR,
        ARCHML_MIR_SHL, ARCHML_MIR_LSHR, ARCHML_MIR_ASHR,
        ARCHML_MIR_EQ, ARCHML_MIR_SLT, ARCHML_MIR_ULT,
        ARCHML_MIR_ADD_CHECKED_S, ARCHML_MIR_SUB_CHECKED_S, ARCHML_MIR_DIV_CHECKED_S
    };
    const uint64_t offsets[] = {
        0, UINT64_C(0) - 8, UINT64_C(0) - 2048, 2040,
        2048, UINT64_C(0) - 2056, 0xff8,
        1, UINT64_MAX, 2047
    };
    const ArchMLBackendStatus offset_status[] = {
        ARCHML_BACKEND_OK, ARCHML_BACKEND_OK, ARCHML_BACKEND_OK, ARCHML_BACKEND_OK,
        ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_UNSUPPORTED, ARCHML_BACKEND_UNSUPPORTED,
        ARCHML_BACKEND_INVALID, ARCHML_BACKEND_INVALID, ARCHML_BACKEND_INVALID
    };
    ArchMLMIRInst x;
    size_t i;

    assert(ARCHML_MIR_CONST == 1 && ARCHML_MIR_MUL_CHECKED_S == 33);
    assert(ARCHML_MIR_LOAD_S8 == 34); /* New operations append to v1. */
    assert(ARCHML_MIR_INT_TO_PTR == 48 && ARCHML_MIR_FUNC_PTR_TO_INT == 49);
    assert(an_shape(ARCHML_MIR_CONST) == 1);
    assert(an_shape(ARCHML_MIR_COPY) == 3);
    assert(an_shape(ARCHML_MIR_PTR_ADD) == 7);
    assert(an_shape(ARCHML_MIR_LOAD) == 3 && an_shape(ARCHML_MIR_STORE) == 6);
    assert(an_shape(ARCHML_MIR_LOAD_S8) == 3 && an_shape(ARCHML_MIR_STORE8) == 6);
    assert(an_shape(ARCHML_MIR_LOAD_PTR) == 3 && an_shape(ARCHML_MIR_STORE_PTR) == 6);
    assert(an_shape(ARCHML_MIR_PTR_TO_INT) == 3 && an_shape(ARCHML_MIR_INT_TO_PTR) == 3);
    assert(an_shape(ARCHML_MIR_FUNC_PTR_TO_INT) == 3 &&
           an_shape(ARCHML_MIR_INT_TO_FUNC_PTR) == 3);
    assert(an_shape(ARCHML_MIR_FRAME_ADDR) == 1 && an_shape(ARCHML_MIR_GLOBAL_ADDR) == 1);
    assert(an_shape(ARCHML_MIR_CALL) == 1);
    assert(an_shape((ArchMLMIROpcode)0) == 0 && an_shape((ArchMLMIROpcode)999) == 0);
    CHECK(inst((ArchMLMIROpcode)0, none, none, none), UNSUPPORTED);
    for (i = 0; i < sizeof integer_ops / sizeof *integer_ops; ++i) {
        ArchMLMIROpcode op = integer_ops[i];
        assert(an_shape(op) == 7);
        CHECK(inst(op, I64, I64, I64), OK);
        CHECK(inst(op, PTR, I64, I64), INVALID);
        CHECK(inst(op, I64, PTR, I64), INVALID);
        CHECK(inst(op, I64, I64, PTR), INVALID);
        CHECK(inst(op, I64, FUNC_PTR, I64), INVALID);
    }

    x = inst(ARCHML_MIR_CONST, I64, none, none);
    x.imm = UINT64_MAX;
    CHECK(x, OK);
    x.dst = PTR;
    CHECK(x, INVALID);
    CHECK(inst(ARCHML_MIR_CONST, I64, I64, none), INVALID);
    CHECK(inst(ARCHML_MIR_COPY, PTR, PTR, none), OK);
    CHECK(inst(ARCHML_MIR_COPY, I64, I64, none), OK);
    CHECK(inst(ARCHML_MIR_COPY, I64, PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_COPY, VOID, VOID, none), INVALID);
    CHECK(inst(ARCHML_MIR_COPY, I64, UINT32_MAX - 1, none), INVALID);
    CHECK(inst(ARCHML_MIR_PTR_ADD, PTR, PTR, I64), OK);
    CHECK(inst(ARCHML_MIR_PTR_ADD, I64, PTR, I64), INVALID);
    CHECK(inst(ARCHML_MIR_PTR_ADD, PTR, I64, I64), INVALID);
    CHECK(inst(ARCHML_MIR_PTR_ADD, PTR, PTR, PTR), INVALID);

    for (i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
        x = inst(ARCHML_MIR_LOAD, I64, PTR, none);
        x.imm = offsets[i];
        check(x, offset_status[i]);
        x = inst(ARCHML_MIR_STORE, none, PTR, I64);
        x.imm = offsets[i];
        check(x, offset_status[i]);
    }
    CHECK(inst(ARCHML_MIR_LOAD, I64, I64, none), INVALID);
    CHECK(inst(ARCHML_MIR_LOAD, PTR, PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_STORE, none, I64, I64), INVALID);
    CHECK(inst(ARCHML_MIR_STORE, none, PTR, PTR), INVALID);
    CHECK(inst(ARCHML_MIR_STORE, I64, PTR, I64), INVALID);

    /* Narrow transfer result/source types and width-specific alignment. */
    for (i = ARCHML_MIR_LOAD_S8; i <= ARCHML_MIR_LOAD_U32; ++i) {
        ArchMLMIROpcode op = (ArchMLMIROpcode)i;
        CHECK(inst(op, I64, PTR, none), OK);
        CHECK(inst(op, PTR, PTR, none), INVALID);
        CHECK(inst(op, I64, I64, none), INVALID);
    }
    x = inst(ARCHML_MIR_LOAD_S8, I64, PTR, none);
    x.imm = 2047;
    CHECK(x, OK);
    x.imm = UINT64_C(0) - 2048;
    CHECK(x, OK);
    x.imm = 2048;
    CHECK(x, UNSUPPORTED);
    x = inst(ARCHML_MIR_LOAD_U16, I64, PTR, none);
    x.imm = 2046;
    CHECK(x, OK);
    x.imm = 2047;
    CHECK(x, INVALID);
    x.imm = UINT64_C(0) - 2047;
    CHECK(x, INVALID);
    x = inst(ARCHML_MIR_LOAD_S32, I64, PTR, none);
    x.imm = 2044;
    CHECK(x, OK);
    x.imm = UINT64_C(0) - 2048;
    CHECK(x, OK);
    x.imm = 2046;
    CHECK(x, INVALID);

    for (i = ARCHML_MIR_STORE8; i <= ARCHML_MIR_STORE32; ++i) {
        ArchMLMIROpcode op = (ArchMLMIROpcode)i;
        CHECK(inst(op, none, PTR, I64), OK);
        CHECK(inst(op, none, PTR, PTR), INVALID);
        CHECK(inst(op, none, I64, I64), INVALID);
    }
    x = inst(ARCHML_MIR_STORE16, none, PTR, I64);
    x.imm = UINT64_C(0) - 2;
    CHECK(x, OK);
    x.imm = UINT64_MAX;
    CHECK(x, INVALID);
    x = inst(ARCHML_MIR_STORE32, none, PTR, I64);
    x.imm = 2044;
    CHECK(x, OK);
    x.imm = 2047;
    CHECK(x, INVALID);

    CHECK(inst(ARCHML_MIR_LOAD_PTR, PTR, PTR, none), OK);
    CHECK(inst(ARCHML_MIR_LOAD_PTR, I64, PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_LOAD_FUNC_PTR, FUNC_PTR, PTR, none), OK);
    CHECK(inst(ARCHML_MIR_LOAD_FUNC_PTR, PTR, PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_STORE_PTR, none, PTR, PTR), OK);
    CHECK(inst(ARCHML_MIR_STORE_PTR, none, PTR, I64), INVALID);
    CHECK(inst(ARCHML_MIR_STORE_FUNC_PTR, none, PTR, FUNC_PTR), OK);
    CHECK(inst(ARCHML_MIR_STORE_FUNC_PTR, none, PTR, PTR), INVALID);
    x = inst(ARCHML_MIR_LOAD_PTR, PTR, PTR, none);
    x.imm = 8;
    CHECK(x, OK);
    x.imm = 4;
    CHECK(x, INVALID);
    x = inst(ARCHML_MIR_STORE_FUNC_PTR, none, PTR, FUNC_PTR);
    x.imm = UINT64_C(0) - 2048;
    CHECK(x, OK);
    x.imm = 2048;
    CHECK(x, UNSUPPORTED);

    CHECK(inst(ARCHML_MIR_PTR_TO_INT, I64, PTR, none), OK);
    CHECK(inst(ARCHML_MIR_PTR_TO_INT, PTR, PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_PTR_TO_INT, I64, FUNC_PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_INT_TO_PTR, PTR, I64, none), OK);
    CHECK(inst(ARCHML_MIR_INT_TO_PTR, I64, I64, none), INVALID);
    CHECK(inst(ARCHML_MIR_INT_TO_PTR, FUNC_PTR, I64, none), INVALID);
    CHECK(inst(ARCHML_MIR_FUNC_PTR_TO_INT, I64, FUNC_PTR, none), OK);
    CHECK(inst(ARCHML_MIR_FUNC_PTR_TO_INT, I64, PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_FUNC_PTR_TO_INT, PTR, FUNC_PTR, none), INVALID);
    CHECK(inst(ARCHML_MIR_INT_TO_FUNC_PTR, FUNC_PTR, I64, none), OK);
    CHECK(inst(ARCHML_MIR_INT_TO_FUNC_PTR, PTR, I64, none), INVALID);
    CHECK(inst(ARCHML_MIR_INT_TO_FUNC_PTR, FUNC_PTR, PTR, none), INVALID);
    x = inst(ARCHML_MIR_PTR_TO_INT, I64, PTR, none);
    x.imm = 1;
    CHECK(x, INVALID);
    x = inst(ARCHML_MIR_FUNC_PTR_TO_INT, I64, FUNC_PTR, none);
    x.imm = 1;
    CHECK(x, INVALID);

    x = inst(ARCHML_MIR_FRAME_ADDR, PTR, none, none);
    CHECK(x, OK);
    x.imm = 1;
    CHECK(x, OK);
    x.imm = 2;
    CHECK(x, INVALID);
    x.imm = UINT64_MAX;
    CHECK(x, INVALID);
    CHECK(inst(ARCHML_MIR_FRAME_ADDR, I64, none, none), INVALID);

    x = inst(ARCHML_MIR_GLOBAL_ADDR, PTR, none, none);
    CHECK(x, INVALID);
    x.symbol = "g";
    CHECK(x, OK);
    x.dst = I64;
    CHECK(x, INVALID);
    x = inst(ARCHML_MIR_CALL, none, none, none);
    CHECK(x, INVALID);
    x.symbol = "callee";
    CHECK(x, OK);
    CHECK(inst(ARCHML_MIR_CALL, none, none, I64), INVALID);
    x.arg_count = 2;
    CHECK(x, INVALID);
    x.args = args;
    CHECK(x, OK);
    x.dst = I64;
    CHECK(x, OK);
    x.dst = PTR;
    CHECK(x, OK);
    x.dst = VOID;
    CHECK(x, INVALID);
    x.dst = PTR;
    x.imm = 1;
    CHECK(x, INVALID);

    x = inst(ARCHML_MIR_COPY, I64, I64, none);
    x.imm = 1;
    CHECK(x, INVALID);
    x.imm = 0;
    x.symbol = "g";
    CHECK(x, INVALID);
    x.symbol = NULL;
    x.args = args;
    CHECK(x, INVALID);
    x.args = NULL;
    x.arg_count = 1;
    CHECK(x, INVALID);
    return 0;
}
"""


class NativeLegalizerTests(unittest.TestCase):
    def test_operand_and_immediate_legality(self):
        cc = shlex.split(os.environ.get("CC", "cc"))
        if not cc or not shutil.which(cc[0]):
            self.skipTest("C compiler is unavailable")
        build_root = Path("/tmp/opencode")
        with tempfile.TemporaryDirectory(prefix="archml-native-legalizer-",
                                         dir=build_root if build_root.is_dir() else None) as tmp:
            root = Path(tmp)
            client = root / "client.c"
            binary = root / "client"
            (root / "TargetNative.h").write_text("#define AN_RV64_HAS_M 1\n", encoding="ascii")
            client.write_text(CLIENT, encoding="utf-8")
            subprocess.run(
                [
                    *cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-pedantic",
                    "-I", str(NATIVE), "-I", str(root), str(NATIVE / "Legalizer.c"),
                    str(client), "-o", str(binary),
                ],
                check=True,
                timeout=30,
            )
            subprocess.run([binary], check=True, timeout=5)
