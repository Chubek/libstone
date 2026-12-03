// ===========================================================================
// semantic_vectors_test.cpp — normative regression vectors (A00, corrective).
//
// Locks the corrected canonical semantics in docs/17-bitvector-semantics.md.
// Covers the explicitly required vectors (instructions 83-85): eq_i32(2,4),
// signed comparisons, sext_i8_to_i16(-1), shifts at operand-width boundaries,
// parallel independent/conflicting writes, trapped children, exhausted shared
// budgets, and undefinedness/conversion/division behaviour.
//
// Standalone build (one line):
//   g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/semantic_vectors_test.cpp -o /tmp/semantic_vectors_test
// ===========================================================================
#include <dynamo/semantic.hpp>

#include <iostream>
#include <map>
#include <string>

using namespace dynamo::sem;

static int PASS = 0, FAIL = 0;
static void ck(bool c, const std::string &m) {
    if (c) { ++PASS; std::cout << "[PASS] " << m << "\n"; }
    else   { ++FAIL; std::cout << "[FAIL] " << m << "\n"; }
}
// Evaluate with a fresh state; return the bits (or 0 if undefined).
static std::uint64_t sh(const SemExpr &e,
                        std::map<std::string, Value> env = {}) {
    MachineState st;
    return eval(e, env, st).value.bits;
}
static bool isundef(const SemExpr &e) {
    MachineState st;
    return !eval(e, {}, st).defined;
}
static SemExpr C(long long v, unsigned w) { return e_const(v, w); }
static SemExpr V(const char *n, unsigned w) { return e_var(n, w); }

int main() {
    // ---------- comparisons at operand width (instruction 83) --------------
    ck(sh(e_cmp(Op::Eq, C(2, 32), C(4, 32))) == 0, "eq_i32(2,4)==0");
    ck(sh(e_cmp(Op::Eq, C(7, 32), C(7, 32))) == 1, "eq_i32(7,7)==1");
    ck(sh(e_cmp(Op::Ne, C(2, 32), C(4, 32))) == 1, "ne_i32(2,4)==1");
    ck(sh(e_cmp(Op::SLT, C(-1, 32), C(1, 32))) == 1, "slt_i32(-1,1)==1");
    ck(sh(e_cmp(Op::SLT, C(1, 32), C(-1, 32))) == 0, "slt_i32(1,-1)==0");
    ck(sh(e_cmp(Op::SLE, C(-1, 32), C(-1, 32))) == 1, "sle_i32(-1,-1)==1");
    ck(sh(e_cmp(Op::SGT, C(1, 32), C(-1, 32))) == 1, "sgt_i32(1,-1)==1");
    ck(sh(e_cmp(Op::ULT, C(-1, 32), C(1, 32))) == 0, "ult_i32(0xFFFFFFFF,1)==0");
    ck(sh(e_cmp(Op::ULT, C(1, 32), C(-1, 32))) == 1, "ult_i32(1,0xFFFFFFFF)==1");
    ck(sh(e_cmp(Op::UGE, C(-1, 32), C(1, 32))) == 1, "uge_i32(0xFFFFFFFF,1)==1");
    {
        SemExpr p = e_cmp(Op::Eq, V("a", 32), V("b", 32));
        p.width = 1; // predicate result width, operands still 32-bit
        MachineState st;
        ck(eval(p, {{"a", {2, 32}}, {"b", {4, 32}}}, st).value.bits == 0,
           "predicate-width eq(2,4)==0 (operand-width compare)");
    }

    // ---------- conversions (instruction 83) ------------------------------
    ck((sh(e_conv(Op::Sext, 16, C(-1, 8))) & 0xFFFF) == 0xFFFF, "sext_i8_to_i16(-1)==0xFFFF");
    ck((sh(e_conv(Op::Sext, 16, C(0x7F, 8))) & 0xFFFF) == 0x007F, "sext_i8_to_i16(0x7F)==0x007F");
    ck((sh(e_conv(Op::Zext, 16, C(-1, 8))) & 0xFFFF) == 0x00FF, "zext_i8_to_i16(0xFF)==0x00FF");
    ck((sh(e_conv(Op::Trunc, 8, C(0x1234, 16))) & 0xFF) == 0x34, "trunc_i16_to_i8(0x1234)==0x34");
    ck(sh(e_conv(Op::Sext, 64, C(-1, 32))) == ~0ULL, "sext_i32_to_i64(-1)==0xFFFF...F");
    ck((sh(e_conv(Op::Bitcast, 8, C(0xABCD, 16))) & 0xFF) == 0xCD, "bitcast low 8 bits");

    // ---------- shifts at operand-width boundaries (instruction 83) -------
    ck(sh(e_bin(Op::Shl, C(1, 8), C(7, 8))) == 0x80, "shl8(1,7)==0x80");
    ck(sh(e_bin(Op::Shl, C(1, 8), C(8, 8))) == 0x00, "shl8(1,8)==0");
    ck(sh(e_bin(Op::Shl, C(1, 32), C(31, 32))) == 0x80000000ULL, "shl32(1,31)==0x80000000");
    ck(sh(e_bin(Op::Shl, C(1, 32), C(32, 32))) == 0x0ULL, "shl32(1,32)==0");
    ck(sh(e_bin(Op::LShr, C(0x80, 8), C(8, 8))) == 0x0ULL, "lshr8(0x80,8)==0");
    ck(sh(e_bin(Op::LShr, C(0x80000000ULL, 32), C(31, 32))) == 1, "lshr32(0x80000000,31)==1");
    ck(sh(e_bin(Op::AShr, C(0x80, 8), C(7, 8))) == 0xFF, "ashr8(0x80,7)==0xFF");
    ck(sh(e_bin(Op::AShr, C(0x80, 8), C(8, 8))) == 0xFF, "ashr8(0x80,8)==0xFF (sign fill)");
    ck(sh(e_bin(Op::AShr, C(0x7F, 8), C(8, 8))) == 0x00, "ashr8(0x7F,8)==0");
    ck(sh(e_bin(Op::Shl, C(1, 64), C(9999, 64))) == 0, "shl64(1,9999)==0 (no UB)");

    // ---------- modular arithmetic / division -----------------------------
    ck((sh(e_bin(Op::Add, C(-1, 32), C(2, 32))) & 0xFFFFFFFF) == 1, "add wraps mod 2^32");
    ck((sh(e_bin(Op::Mul, C(0x10000, 32), C(0x10000, 32))) & 0xFFFFFFFF) == 0, "mul wraps mod 2^32");
    ck((sh(e_unary(Op::Neg, C(-128, 8))) & 0xFF) == 0x80, "neg_i8(-128)==0x80");
    ck(sh(e_bin(Op::UDiv, C(7, 32), C(2, 32))) == 3, "udiv(7,2)==3");
    ck(sh(e_bin(Op::URem, C(7, 32), C(2, 32))) == 1, "urem(7,2)==1");
    ck((sh(e_bin(Op::SDiv, C(-7, 32), C(2, 32))) & 0xFFFFFFFF) == 0xFFFFFFFDULL, "sdiv(-7,2)==-3");
    ck((sh(e_bin(Op::SRem, C(-7, 32), C(2, 32))) & 0xFFFFFFFF) == 0xFFFFFFFFULL, "srem(-7,2)==-1");
    {
        MachineState a; (void)eval(e_bin(Op::UDiv, C(1, 32), C(0, 32)), {}, a);
        MachineState b; (void)eval(e_bin(Op::SDiv, C(1, 32), C(0, 32)), {}, b);
        ck(a.trapped && b.trapped, "division by zero traps (unsigned + signed)");
    }
    ck((sh(e_bin(Op::SDiv, C(-2147483647LL - 1, 32), C(-1, 32))) & 0xFFFFFFFF) == 0x80000000ULL,
       "sdiv(min32,-1)==min32 (defined wrap)");
    ck(sh(e_bin(Op::SRem, C(-2147483647LL - 1, 32), C(-1, 32))) == 0, "srem(min32,-1)==0 (defined)");

    // ---------- undefinedness / poison / budget ---------------------------
    ck(isundef(e_unary(Op::Neg, e_undef(32))), "Neg(Undef) undefined");
    ck(isundef(e_bin(Op::Add, e_undef(32), C(1, 32))), "Add(Undef,1) undefined");
    ck(isundef(e_cmp(Op::Eq, e_undef(32), C(1, 32))), "Eq(Undef,1) undefined");
    ck(isundef(e_select(e_undef(1), C(1, 32), C(2, 32))), "Select(Undef,..) undefined");
    {
        MachineState fst;
        auto fr = eval(e_freeze(e_undef(32)), {}, fst);
        ck(fr.defined && fr.value.bits == 0, "Freeze(Undef)==0 (defined)");
    }
    {
        MachineState st; (void)eval(e_store(C(4, 32), e_undef(32)), {}, st);
        MachineState st2; (void)eval(e_state_write("s", e_undef(32)), {}, st2);
        ck(!st.memory.count(4) && !st2.slots.count("s"),
           "Store/StateWrite(undef value) do not commit");
    }
    {
        MachineState st; st.max_steps = 0;
        ck(!eval(e_bin(Op::Add, C(1, 32), C(2, 32)), {}, st).defined && st.budget_exhausted,
           "max_steps=0 -> undefined + budget_exhausted");
    }
    {
        MachineState st; st.max_steps = 3;
        (void)eval(e_seq({C(1, 32), C(2, 32), C(3, 32), C(4, 32), C(5, 32)}), {}, st);
        ck(st.budget_exhausted, "Seq shares step budget");
    }

    // ---------- machine state --------------------------------------------
    {
        MachineState st;
        ck(!eval(e_state_read("absent", 32), {}, st).defined, "StateRead(unwritten) undefined");
        (void)eval(e_state_write("x", C(42, 32)), {}, st);
        ck(eval(e_state_read("x", 32), {}, st).value.bits == 42, "StateRead after write");
        ck(sh(e_load(32, C(0, 32))) == 0, "Load(unwritten memory)==0 (zero-init)");
    }

    // ---------- parallel (instructions 84) --------------------------------
    {
        MachineState st;
        (void)eval(e_parallel({e_state_write("x", C(1, 32)), e_state_write("y", C(2, 32))}), {}, st);
        ck(!st.trapped && st.slots["x"] == 1 && st.slots["y"] == 2, "parallel independent writes commit");
    }
    {
        MachineState st;
        (void)eval(e_parallel({e_state_write("x", C(1, 32)), e_state_write("x", C(1, 32))}), {}, st);
        ck(!st.trapped && st.slots["x"] == 1, "parallel identical writes: no conflict");
    }
    {
        MachineState st;
        (void)eval(e_parallel({e_state_write("x", C(1, 32)), e_state_write("x", C(2, 32))}), {}, st);
        ck(st.trapped && !st.slots.count("x"), "parallel conflicting writes trap, no commit");
    }
    {
        MachineState st;
        (void)eval(e_parallel({e_seq({e_state_write("x", C(1, 32))}), e_trap()}), {}, st);
        ck(st.trapped && !st.slots.count("x"), "parallel trapped child traps whole, no writes");
    }
    {
        MachineState st; st.max_steps = 3;
        (void)eval(e_parallel({C(1, 32), C(2, 32), C(3, 32), C(4, 32), C(5, 32)}), {}, st);
        ck(st.budget_exhausted, "parallel children share the step budget");
    }

    // ---------- calls ------------------------------------------------------
    {
        SemanticModel m("t");
        OperationDecl dbl{};
        dbl.name = "dbl"; dbl.representation = "custom";
        dbl.operands = {{"x", t_int(32)}};
        dbl.results = {{"r", t_int(32)}};
        dbl.semantics = e_bin(Op::Add, V("x", 32), V("x", 32));
        (void)m.add_operation(dbl);
        MachineState st;
        auto r = eval(e_call("dbl", {C(21, 32)}), {}, st, &m);
        ck(r.defined && (r.value.bits & 0xFFFFFFFF) == 42, "Call dbl(21)==42 via model");
        ck(!eval(e_call("nope", {}), {}, st, &m).defined, "Call unknown op undefined");
        ck(!eval(e_call("dbl", {e_undef(32)}), {}, st, &m).defined, "Call with undefined arg undefined");
    }

    std::cout << "\n==== SEMANTIC VECTORS: PASS=" << PASS << " FAIL=" << FAIL << " ====\n";
    return FAIL == 0 ? 0 : 1;
}
