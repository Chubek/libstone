#include "ccamr/native_risc.hpp"
#include "ccamr/vm.hpp"

#include <cstdio>
#include <fstream>
#include <string>

namespace {

using namespace ccamr;
using namespace ccamr::native_risc;

int failures = 0;
void check(bool condition, std::string_view message) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %.*s\n", static_cast<int>(message.size()), message.data());
        ++failures;
    }
}

constexpr const char* linked_source =
    "local function f(a,b) return a+b, a//b end return 7, f(40,2)";

constexpr const char* scalar_sources[] = {
    "return 0x7fffffffffffffff + 1", "return 0x8000000000000000 - 1",
    "return -(0x8000000000000000)", "return 0x7fffffffffffffff * 3",
    "return (3.5 * 2.0 + 1.0 - 0.5) / 2.0",
    "return -3 // 2 + -3 % 2 + 2 ^ 5 + 2.5",
    "return (~3 & 7 | 8) ~ 2", "return (1 << 64) | (8 >> -2)",
    "return 9007199254740993 > 9007199254740992.0",
    "local n=0.0/0.0 return n ~= n and not (n <= 0.0) and not (n > 0.0)",
    "local a,b=-1.5,2.0 return a~=b and a==a and a<b and a<=a and b>a and b>=b",
    "local a,b=-2,1 return a~=b and a==a and a<b and a<=a and b>a and b>=b",
    "local a=0 local n=7 while n>0 do a=a+n n=n-1 end return a",
    "local a=nil if a then return 13 end if 0 then return not false end return false",
    "local function f(a,b) return a==nil and b==nil end local v=f() return v",
    ("local function f(a,b) return a+b,a-b end local p,q,r=f(17,4) "
     "return p==21 and q==13 and r==nil"),
    "local function f() return 1,2,3 end local p=9 f() local q=f() return p*10+q",
    "local function f() end local a=f() return a==nil",
    "local function f(self,n) if n==0 then return n end return self(self,n-1) end return f(f,2000)",
};

bool has_word(const std::vector<std::uint8_t>& bytes, std::uint32_t expected) {
    for (std::size_t offset = 0; offset + 4 <= bytes.size(); offset += 4) {
        std::uint32_t word = 0;
        for (unsigned i = 0; i < 4; ++i)
            word |= static_cast<std::uint32_t>(bytes[offset + i]) << (8 * i);
        if (word == expected) return true;
    }
    return false;
}

void check_artifacts(ISA isa, const char* path) {
    const bool a64 = isa == ISA::aarch64;
    const Program source = compile(linked_source);
    const auto image = emit(isa, source);
    check(image.ok && image.functions.size() == 2, image.error);
    check(has_word(image.text, a64 ? 0x8b0a0129 : 0x006282b3), "native tagged integer add");
    check(has_word(image.text, a64 ? 0xd65f03c0 : 0x00008067), "native return");
    const auto fp = emit(isa, compile("return 3.5 * 2.0"));
    check(fp.ok && has_word(fp.text, a64 ? 0x1e610800 : 0x12107053), "native double multiply");
    const auto object = emit_relocatable(isa, source);
    check(object.ok && object.elf.size() > image.text.size(), object.error);
    if (object.elf.size() >= 64) {
        check(object.elf[0] == 0x7f && object.elf[4] == 2 && object.elf[5] == 1 &&
              object.elf[16] == 1 && object.elf[18] == (a64 ? 183 : 243) &&
              object.elf[19] == 0 && object.elf[48] == (a64 ? 0 : 4),
              "ELF64 little-endian ET_REL machine and flags");
        check(std::equal(image.text.begin(), image.text.end(), object.elf.begin() + 64),
              "object text exactly matches JIT image");
    }
    check(object.elf == emit_relocatable(isa, source).elf, "deterministic object bytes");
    if (path != nullptr) {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(object.elf.data()),
                   static_cast<std::streamsize>(object.elf.size()));
        check(file.good(), "write linked-object test fixture");
    }

    for (const char* positive : scalar_sources) {
        try {
            const auto code = emit(isa, compile(positive));
            check(code.ok, std::string(positive) + ": " + code.error);
        } catch (const Error& error) {
            check(false, std::string(positive) + ": " + error.what());
        }
    }
    for (const char* unsupported : {
             "return {}",
             "return 'string'",
             "return ...",
             "local x=1 local function f() return x end local a=f() return a",
             "local function f(...) return ... end return f(1)",
             "local function f(...) return 1 end return 0,f(1)",
             "local function f(x) return x end return f(f(1))",
         }) {
        const auto rejected = emit(isa, compile(unsupported));
        check(!rejected.ok && rejected.text.empty() && !rejected.error.empty(), unsupported);
    }
    const auto numeric_for = emit(isa, compile("for i = 1, 2 do end"));
    check(!numeric_for.ok && numeric_for.text.empty() &&
              numeric_for.error.find("FORPREP") != std::string::npos,
          "numeric for rejected before RISC lowering");
    auto malformed = compile("return 42");
    malformed.functions[0].code[0].a = UINT32_MAX;
    check(!emit(isa, malformed).ok, "malformed bytecode rejected");
    auto marked_jump = compile("local x=0 while true do x=x+1 end");
    for (auto& in : marked_jump.functions[marked_jump.main].code)
        if (in.op == CCAMR_OP_JMP) in.b = 1;
    check(!emit(isa, marked_jump).ok, "goto live-local metadata rejected");
}

void check_execution(ISA isa) {
    for (const char* source : scalar_sources) {
        const auto module = NativeModule::compile(isa, compile(source));
        if (!module.supported()) {
            check(false, std::string(source) + ": " + module.error());
            continue;
        }
        const auto result = module.execute({});
        check(result.ok && result.results.size() == 1 && result.steps != 0 &&
              raw_equal(result.results[0], run(source)), std::string(source) + ": " + result.error);
    }

    Program wide;
    wide.functions.emplace_back();
    auto& large = wide.functions[0];
    large.num_slots = large.max_stack = 4096;
    large.slots.resize(large.num_slots);
    large.code.resize(1500);
    large.code[0] = {CCAMR_OP_JMP, 1500};
    large.code.push_back({CCAMR_OP_LOADK, 4093, 0});
    large.code.push_back({CCAMR_OP_LOADK, 4094, 1});
    large.code.push_back({CCAMR_OP_MUL, 4095, 4093, 4094});
    large.code.push_back({CCAMR_OP_RETURN, 4095, 1});
    large.constants = {Value(3.5), Value(2.0)};
    large.spans.resize(large.code.size());
    const auto wide_result = NativeModule::compile(isa, wide).execute({});
    check(wide_result.ok && wide_result.results.size() == 1 && wide_result.steps == 5 &&
          raw_equal(wide_result.results[0], VM().execute(wide)),
          "long branch, maximum native frame and large slot displacements");

    const auto result = NativeModule::compile(isa, compile(linked_source)).execute({});
    check(result.ok && result.results.size() == 3 &&
          raw_equal(result.results[0], Value(std::int64_t{7})) &&
          raw_equal(result.results[1], Value(std::int64_t{42})) &&
          raw_equal(result.results[2], Value(std::int64_t{20})), "fixed prefix and open return");

    Limits short_run;
    short_run.instructions = 36;
    const auto infinite = NativeModule::compile(isa, compile("local x=0 while true do x=x+1 end"));
    const auto limited = infinite.execute({}, short_run);
    check(limited.status == NativeStatus::limit && limited.steps == 37, "step-limit propagation");
    const auto recursive = NativeModule::compile(isa, compile(
        "local function f(self) local x=self(self) return x end return 0,f(f)"));
    Limits shallow;
    shallow.nesting = 3;
    check(recursive.execute({}, shallow).status == NativeStatus::limit, "native recursion bound");
    const auto call = NativeModule::compile(isa, compile(linked_source));
    if (call.supported()) {
        Limits one_frame;
        one_frame.stack = 0;
        for (const auto& function : call.functions())
            one_frame.stack = std::max(one_frame.stack,
                                       static_cast<std::size_t>(function.num_slots));
        check(call.execute({}, one_frame).status == NativeStatus::limit,
              "native slot limit applies across nested frames");
    }
    check(NativeModule::compile(isa, compile("return 1//0")).execute({}).status ==
          NativeStatus::arithmetic_error, "arithmetic helper error");
    check(NativeModule::compile(isa, compile("local f=nil local a=f() return a")).execute({}).status ==
          NativeStatus::call_error, "call error");
    check(NativeModule::compile(isa, compile("local function f() end return f")).execute({}).status ==
          NativeStatus::unsupported, "closure result refused across value boundary");

    auto raised = compile("return 42");
    auto& code = raised.functions[raised.main].code;
    for (auto& in : code) {
        if (in.op == CCAMR_OP_RETURN && in.b == 1) {
            in.op = CCAMR_OP_ERROR;
            break;
        }
    }
    const auto failure = NativeModule::compile(isa, raised).execute({});
    check(failure.status == NativeStatus::raised && failure.error == "42", "explicit error exit");
}

} // namespace

#ifdef CCAMR_TEST_LINK_OBJECT
extern "C" std::int32_t ccamr_native_entry(ccamr::native_amd64::NativeContext*,
    const NativeValue*, std::uint32_t, NativeValue*, std::uint32_t, std::uint32_t*);
extern "C" decltype(ccamr_native_entry) ccamr_native_proto_0, ccamr_native_proto_1;

static void check_linked_object() {
    const NativeEntry functions[] = {ccamr_native_proto_0, ccamr_native_proto_1};
    auto context = make_context(functions, 2);
    NativeValue output[2];
    std::uint32_t count = 0;
    const auto status = ccamr_native_entry(&context.scalar, nullptr, 0, output, 2, &count);
    check(status == 0 && count == 3 && output[0].as_integer() == 7 &&
          output[1].as_integer() == 42 && context.scalar.steps != 0,
          "linked target object executes; out_count includes truncated results");
    count = 0;
    check(ccamr_native_entry(&context.scalar, nullptr, 0, nullptr, 0, &count) == 0 && count == 3,
          "linked target accepts zero result capacity");
}
#endif

int main(int argc, char** argv) {
    check_artifacts(ISA::aarch64, argc == 3 ? argv[1] : nullptr);
    check_artifacts(ISA::riscv64, argc == 3 ? argv[2] : nullptr);
    for (const auto isa : {ISA::aarch64, ISA::riscv64}) {
        if (host_supports_jit(isa)) {
            check_execution(isa);
            std::puts(isa == ISA::aarch64 ? "executed AArch64 AAPCS64 JIT" : "executed RV64 LP64D JIT");
        } else {
            check(!NativeModule::compile(isa, compile("return 1")).supported(),
                  "foreign JIT refused");
        }
    }
#ifdef CCAMR_TEST_LINK_OBJECT
    check_linked_object();
    std::puts("executed linked native ELF64 object");
#endif
    return failures != 0;
}
