// Backend honesty tests: opcode-number agreement across Amalgam8, the
// generated header, the VMWeave spec and the runtime table; VMWeave spec
// validation/regeneration when the CLI is available; value-ABI round trips;
// Lua wrapping-integer semantics; the backend_status truth table; and (on
// Linux x86-64) exact machine-code bytes executed through W^X mmap.
//
// Run from the worktree root:
//   g++ -std=c++17 -Iinclude -Wall -Wextra -Wpedantic -Werror tests/backend_test.cpp -o /tmp/backend_test && /tmp/backend_test
#include "ccamr/backends.hpp"
#include "ccamr/bytecode.hpp"
#include "ccamr/generated_opcodes.hpp"
#include "ccamr/value.hpp"
#include "ccamr/tape.hpp"
#include "ccamr/vmweave_runtime.hpp"
#include "ccamr/vm.hpp"
#include "../native/amd64_emit.hpp"
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <cstring>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace {

int failures = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        if (!(condition)) {                                                    \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": "       \
                      << #condition << "\n";                                   \
            ++failures;                                                        \
        }                                                                      \
    } while (false)

bool same_value(const ccamr::Value& a, const ccamr::Value& b);

bool exists(const std::string& path) {
    std::ifstream in(path);
    return in.good();
}

std::string root() {
    std::string dir = ".";
    for (int i = 0; i < 6; ++i) {
        if (exists(dir + "/amalgam8/Opcodes.am8")) return dir;
        dir += "/..";
    }
    return ".";
}

std::string read_file(const std::string& path) {
    std::ifstream in(path);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::vector<std::string> strip_prefix(std::vector<std::string> names) {
    for (std::string& name : names) {
        const std::string prefix = "CCAMR_OP_";
        if (name.compare(0, prefix.size(), prefix) == 0) name = name.substr(prefix.size());
    }
    return names;
}

// Amalgam8 enum: whitespace-separated CCAMR_OP_* tokens inside (enum
// ccamr_opcode ... ), excluding the trailing COUNT sentinel.
std::vector<std::string> parse_am8(const std::string& text) {
    std::vector<std::string> names;
    const std::size_t start = text.find("(enum ccamr_opcode");
    const std::size_t end = text.find("(enum ccamr_mm_event", start);
    if (start == std::string::npos || end == std::string::npos) return names;
    std::istringstream words(text.substr(start, end - start));
    std::string word;
    while (words >> word) {
        while (!word.empty() && (word.front() == '(' || word.front() == ')')) word.erase(word.begin());
        while (!word.empty() && (word.back() == ')' || word.back() == '(')) word.pop_back();
        if (word.compare(0, 9, "CCAMR_OP_") == 0) {
            if (word == "CCAMR_OP_COUNT") break;
            names.push_back(word);
        }
    }
    return strip_prefix(names);
}

// Generated header: one enumerator per line inside the first enum.
std::vector<std::string> parse_header(const std::string& text) {
    std::vector<std::string> names;
    const std::size_t start = text.find("typedef enum ccamr_opcode {");
    const std::size_t end = text.find("} ccamr_opcode;", start);
    if (start == std::string::npos || end == std::string::npos) return names;
    std::istringstream lines(text.substr(start, end - start));
    std::string line;
    while (std::getline(lines, line)) {
        const std::size_t open = line.find("CCAMR_OP_");
        if (open == std::string::npos) continue;
        std::size_t close = open;
        while (close < line.size() &&
               (std::isalnum(static_cast<unsigned char>(line[close])) || line[close] == '_')) {
            ++close;
        }
        const std::string name = line.substr(open, close - open);
        if (name == "CCAMR_OP_COUNT") break;
        names.push_back(name);
    }
    return strip_prefix(names);
}

// Lua spec: entries of the form {N,"NAME",...} in the `ops` table.
std::vector<std::string> parse_spec(const std::string& text) {
    std::vector<std::string> names;
    const std::size_t start = text.find("local ops = {");
    const std::size_t end = text.find("local flow", start);
    if (start == std::string::npos || end == std::string::npos) return names;
    const std::string body = text.substr(start, end - start);
    std::size_t i = 0;
    while ((i = body.find('{', i)) != std::string::npos) {
        std::size_t j = i + 1;
        while (j < body.size() && std::isspace(static_cast<unsigned char>(body[j]))) ++j;
        const std::size_t digits = j;
        while (j < body.size() && body[j] >= '0' && body[j] <= '9') ++j;
        if (j == digits) { ++i; continue; }
        while (j < body.size() && (body[j] == ' ' || body[j] == ',')) ++j;
        if (j >= body.size() || body[j] != '"') { ++i; continue; }
        const std::size_t quote = body.find('"', j + 1);
        if (quote == std::string::npos) break;
        names.push_back(body.substr(j + 1, quote - j - 1));
        i = quote + 1;
    }
    return names;
}

void check_opcode_agreement() {
    const std::string base = root();
    const std::string am8 = read_file(base + "/amalgam8/Opcodes.am8");
    const std::string header = read_file(base + "/include/ccamr/generated_opcodes.hpp");
    const std::string spec = read_file(base + "/vmweave/ccamr_bytecode.lua");
    CHECK(!am8.empty());
    CHECK(!header.empty());
    CHECK(!spec.empty());
    const std::vector<std::string> from_am8 = parse_am8(am8);
    const std::vector<std::string> from_header = parse_header(header);
    const std::vector<std::string> from_spec = parse_spec(spec);
    CHECK(from_am8.size() == ccamr::vmweave::kOpcodeCount);
    CHECK(from_header.size() == ccamr::vmweave::kOpcodeCount);
    CHECK(from_spec.size() == ccamr::vmweave::kOpcodeCount);
    for (std::size_t i = 0; i < ccamr::vmweave::kOpcodeCount; ++i) {
        const std::string runtime = ccamr::vmweave::opcode_name(
            static_cast<std::uint32_t>(i));
        CHECK(runtime == from_am8[i]);
        CHECK(runtime == from_header[i]);
        CHECK(runtime == from_spec[i]);
    }
}

std::string shell_quote(const std::string& value) {
    std::string out = "'";
    for (char c : value) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

bool executable(const std::string& path) {
    return !path.empty() && std::system(("test -x " + shell_quote(path)).c_str()) == 0;
}

// VMWeave is a build-time generator: run it only when the CLI is present.
// Absence is a clean skip, never a silent pass of generated behavior.
void check_vmweave_cli() {
    const std::string base = root();
    std::string cli;
    if (const char* env = std::getenv("VMWEAVE_CLI")) cli = env;
    if (cli.empty()) {
        cli = "/mnt/nvme/libstone/build/llsynth-vmgen-limestone-mk/vmweave/vmweave-cli";
    }
    if (!executable(cli)) {
        std::cout << "backend_test: vmweave-cli unavailable, skipping generation check\n";
        return;
    }
    namespace fs = std::filesystem;
    struct Scratch {
        fs::path path;
        ~Scratch() {
            std::error_code ignored;
            fs::remove_all(path, ignored);
        }
    };
    const fs::path temp = fs::temp_directory_path() /
        ("ccamr-backend-vmweave-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(temp)) {
        CHECK(false);
        return;
    }
    const Scratch scratch{temp};
    const std::string spec = base + "/vmweave/ccamr_bytecode.lua";
    const std::string log = (scratch.path / "generator.log").string();
    const std::string check = shell_quote(cli) + " --check " + shell_quote(spec) +
                              " > " + shell_quote(log) + " 2>&1";
    CHECK(std::system(check.c_str()) == 0);
    const std::string out_dir = scratch.path.string();
    const std::string generate = shell_quote(cli) +
                                 " --generate -o " + shell_quote(out_dir) + " " +
                                 shell_quote(spec) + " > " + shell_quote(log) + " 2>&1";
    CHECK(std::system(generate.c_str()) == 0);
    const std::string generated = read_file(out_dir + "/CCAMRBytecode.h");
    CHECK(!generated.empty());
    CHECK(generated.find("#define CCAMRBytecode_opcode_OP_ADD 6u") != std::string::npos);
    CHECK(generated.find("#define CCAMRBytecode_opcode_OP_RESUME 61u") != std::string::npos);
    const std::string packaged_path = out_dir + "/generated_vmweave_dispatch.hpp";
    const std::string package = "python3 " + shell_quote(base + "/vmweave/package_runtime.py") +
                                " " + shell_quote(out_dir) + " " + shell_quote(packaged_path);
    CHECK(std::system(package.c_str()) == 0);
    const std::string packaged = read_file(packaged_path);
    CHECK(!packaged.empty());
    CHECK(packaged == read_file(base + "/include/ccamr/generated_vmweave_dispatch.hpp"));
}

void check_value_abi() {
    using ccamr::vmweave::VmCell;
    using ccamr::vmweave::VmTag;
    VmCell cell;
    CHECK(ccamr::vmweave::encode_value(ccamr::Value(), 0, 0, cell));
    CHECK(cell.tag == VmTag::nil);
    CHECK(ccamr::vmweave::encode_value(ccamr::Value(true), 0, 0, cell));
    CHECK(cell.tag == VmTag::boolean && cell.as_boolean());
    CHECK(ccamr::vmweave::encode_value(ccamr::Value(std::int64_t(-7)), 0, 0, cell));
    CHECK(cell.tag == VmTag::integer && cell.as_integer() == -7);
    CHECK(ccamr::vmweave::encode_value(ccamr::Value(1.5), 0, 0, cell));
    CHECK(cell.tag == VmTag::floating && cell.as_floating() == 1.5);
    CHECK(ccamr::vmweave::encode_value(ccamr::Value("hello"), 7, 0, cell));
    CHECK(cell.tag == VmTag::string_handle && cell.payload == 7);
    CHECK(ccamr::vmweave::cell_valid(cell, 8));
    CHECK(!ccamr::vmweave::cell_valid(cell, 6));
    CHECK(!ccamr::vmweave::cell_valid(VmCell::make_handle(VmTag::table_handle, 0), 8));
    CHECK(!ccamr::vmweave::encode_value(ccamr::Value("hello"), 0, 0, cell));
    // Bit-level integer round trip, including every edge value.
    for (std::int64_t v : {std::int64_t(0), std::int64_t(1), std::int64_t(-1),
                           std::int64_t(INT64_MAX), std::int64_t(INT64_MIN)}) {
        CHECK(cell_valid(VmCell::make_integer(v), 0));
        CHECK(VmCell::make_integer(v).as_integer() == v);
    }
}

void check_wrapping_integers() {
    using namespace ccamr::vmweave;
    CHECK(wrap_add(INT64_MAX, 1) == INT64_MIN);
    CHECK(wrap_add(INT64_MIN, -1) == INT64_MAX);
    CHECK(wrap_sub(INT64_MIN, 1) == INT64_MAX);
    CHECK(wrap_mul(INT64_MAX, 2) == -2);
    CHECK(wrap_neg(INT64_MIN) == INT64_MIN);
    bool ok = false;
    CHECK(wrap_idiv(INT64_MIN, -1, ok) == INT64_MIN && ok);
    CHECK(wrap_idiv(7, -2, ok) == -4 && ok);
    CHECK(wrap_mod(-7, 3, ok) == 2 && ok);
    CHECK(wrap_mod(7, -3, ok) == -2 && ok);
    CHECK(!wrap_mod(1, 0, ok) && !ok);
    CHECK(logical_shift(1, 63) == INT64_MIN);
    CHECK(logical_shift(1, 64) == 0);
    CHECK(logical_shift(1, -1) == 0);
    CHECK(logical_shift(-1, -1) == INT64_MAX);
}

ccamr::Value eval(const std::string& source) {
    const ccamr::Program program = ccamr::compile(source);
    return ccamr::vmweave::run_tape(program);
}

void check_tape_runtime() {
    CHECK(eval("return 2 + 3 * 4").as_integer() != nullptr);
    CHECK(*eval("return 2 + 3 * 4").as_integer() == 14);
    CHECK(*eval("return 9223372036854775807 + 1").as_integer() == INT64_MIN);
    CHECK(*eval("return 7 // -2").as_integer() == -4);
    CHECK(*eval("return -7 % 3").as_integer() == 2);
    CHECK(*eval("return 1 << 70").as_integer() == 0);
    CHECK(*eval("return -1 >> 1").as_integer() == INT64_MAX);
    CHECK(eval("return 3 > 2").truthy());
    CHECK(eval("return not false").truthy());
    CHECK(*eval("return #'abcd'").as_integer() == 4);
    CHECK(*eval("return 'ab' .. 'cd'").as_string() == std::string("abcd"));
    CHECK(eval("return {}").is_nil());  // object results decay to nil
    CHECK(*eval("return 1, 2").as_integer() == 1);
}

// Compare the reference VM and generated tape dispatch. Managed bytecode must
// actually stay on generated dispatch, including calls back from native seams.
void check_tape_managed_execution() {
    using namespace ccamr::vmweave;
    const char* cases[] = {
        "local t = {1, 2}; return t[1] + t[2]",
        "local t = {}; t.x = 5; return t.x",
        "local t = {x = 1}; t.x = t.x + 1; return t.x",
        "local function f(a, b) return a + b end; return f(2, 3)",
        "local function f(...) return select('#', ...) end; return f(1, 2, 3)",
        "local function f(a, b) return a + b end; return f(2, 3) + 1",
        "local function mk(x) return function(y) return x + y end end; "
        "local f = mk(4); return f(5)",
        "local function mk() local n = 0; return function() n = n + 1; "
        "return n end end; local f = mk(); f(); f(); return f()",
        "local obj = {}; function obj:add(v) return self.base + v end; "
        "obj.base = 10; return obj:add(5)",
        "local function f(x) return x + 1 end; local function g(x) return f(x) end; "
        "return g(41)",
        "local mt = {__index = function(_, k) return k * 2 end}; "
        "local t = setmetatable({}, mt); return t[7]",
        "local mt = {__newindex = function(t, k, v) rawset(t, k, v + 1) end}; "
        "local t = setmetatable({}, mt); t.x = 1; return t.x",
        "local mt = {__add = function(a, b) return a.v + b.v end}; "
        "local a = setmetatable({v = 2}, mt); local b = setmetatable({v = 3}, mt); "
        "return a + b",
        "local mt = {__eq = function() return true end}; "
        "return setmetatable({}, mt) == setmetatable({}, mt)",
        "local mt = {__len = function() return 42 end}; "
        "return #setmetatable({}, mt)",
        "local mt = {__concat = function(a, b) return a.v .. b.v end}; "
        "return setmetatable({v = 'a'}, mt) .. setmetatable({v = 'b'}, mt)",
        "local mt = {__call = function(self, v) return self.base + v end}; "
        "local f = setmetatable({base = 7}, mt); return f(5)",
        "local function f() return 1, 2, 3 end; local a, b, c = f(); return a + b + c",
        "local function f() return 1, 2 end; local a, b = f(); return b",
        "local function f(...) local a, b = ...; return a + b end; return f(2, 3)",
        "local co = coroutine.create(function(t) coroutine.yield(t.x); return t.x + 1 end); "
        "local a, x = coroutine.resume(co, {x = 7}); collectgarbage('collect'); "
        "local b, y = coroutine.resume(co); return a and b and x * 10 + y",
        "local co = coroutine.create(function() return pcall(function() "
        "coroutine.yield(4); return 5 end) end); "
        "local _, x = coroutine.resume(co); local ok, protected, y = coroutine.resume(co); "
        "return ok and protected and x * 10 + y",
        "local n = 0; local ok = pcall(function() "
        "local x <close> = setmetatable({}, {__close = function(_, err) "
        "if err == 'stop' then n = n + 1 end end}); error('stop', 0) end); "
        "return not ok and n",
        "local n = 0; do local x <close> = setmetatable({}, "
        "{__close = function() n = n + 2 end}); end; return n",
        "return 2 + 3 * 4",
        "return 'ab' .. 'cd'",
        "local s = 0; for i = 1, 5 do s = s + i end; return s",
        "local s = 0; for i = '1', 2, 0.5 do s = s + i end; return s",
        "local n = 0; for i = 0x7ffffffffffffffe, 0x7fffffffffffffff do n = n + 1 end; return n",
    };
    for (const char* source : cases) {
        TapeStats stats;
        try {
            const ccamr::Value expected = ccamr::run(source);
            const ccamr::Value actual = run_tape(lower_to_tape(ccamr::compile(source)), {}, &stats);
            CHECK(same_value(expected, actual));
        } catch (const ccamr::Error& e) {
            std::cerr << "Unexpected error in " << source << ": " << e.what() << '\n';
            ++failures;
            continue;
        }
        CHECK(stats.path == TapePath::generated_dispatch);
        CHECK(stats.fallbacks == 0);
        CHECK(stats.steps > 0);
    }
    std::cout << "generated tape dispatch: " << std::size(cases) << " programs\n";

    const char* error_cases[] = {
        "return 'x' + 1",
        "return 1 // 0",
        "local t = {}; return t.x.y",
        "error('boom')",
        "local function f() error({}) end; f()",
        "for i = 5, 1, 0 do end",
        "for i = 1, {}, 1 do end",
    };
    for (const char* source : error_cases) {
        std::string reference;
        try { (void)ccamr::run(source); }
        catch (const ccamr::Error& e) { reference = e.what(); }
        std::string tape;
        TapeStats stats;
        try { (void)run_tape(lower_to_tape(ccamr::compile(source)), {}, &stats); }
        catch (const ccamr::Error& e) { tape = e.what(); }
        CHECK(!reference.empty());
        CHECK(reference == tape);
        CHECK(stats.path == TapePath::generated_dispatch && stats.fallbacks == 0);
        CHECK(stats.steps > 0);
    }
}

void check_backend_status() {
    using namespace ccamr;
    const std::vector<BackendInfo> inventory = backend_inventory();
    CHECK(inventory.size() == 3);
    CHECK(inventory[0].backend == Backend::reference_vm && inventory[0].available);
    CHECK(inventory[1].backend == Backend::vmweave && inventory[1].available);
    CHECK(inventory[1].readiness == Readiness::prototype);
    // The inventory must say what actually runs: lowering + tape runtime.
    CHECK(inventory[1].detail.find("lower_to_tape") != std::string::npos);
    CHECK(inventory[1].detail.find("differential") != std::string::npos);
    CHECK(inventory[1].detail.find("generated dispatch") != std::string::npos);
    CHECK(inventory[1].detail.find("shared") != std::string::npos);
    bool jmp_blocker = false;
    for (const std::string& blocker : inventory[1].blockers) {
        if (blocker.find("JMP") != std::string::npos) jmp_blocker = true;
    }
    CHECK(jmp_blocker);
    CHECK(inventory[2].backend == Backend::native && inventory[2].available);
    CHECK(inventory[2].readiness == Readiness::prototype);
    CHECK(!inventory[2].blockers.empty());

    Target reference;
    reference.backend = Backend::reference_vm;
    CHECK(backend_status(reference).available);
    Target tape;
    tape.backend = Backend::vmweave;
    tape.triple = "x86_64-unknown-linux-gnu";
    const BackendStatus tape_status = backend_status(tape);
    CHECK(tape_status.available);
    CHECK(tape_status.readiness == Readiness::prototype);
    CHECK(!tape_status.blockers.empty());
    CHECK(tape_status.detail.find("lower_to_tape") != std::string::npos);
    for (Architecture arch : {Architecture::amd64, Architecture::aarch64,
                              Architecture::riscv64}) {
        Target native;
        native.backend = Backend::native;
        native.architecture = arch;
        const BackendStatus status = backend_status(native);
        CHECK(!status.available);
        CHECK(status.readiness == Readiness::unavailable);
        CHECK(!status.blockers.empty());
    }
    for (const Target& native : {
             Target{Backend::native, Architecture::aarch64, "aarch64-unknown-linux-gnu"},
             Target{Backend::native, Architecture::riscv64, "riscv64-unknown-linux-gnu"}}) {
        const auto isa = native.architecture == Architecture::aarch64
            ? native_risc::ISA::aarch64 : native_risc::ISA::riscv64;
        const auto status = backend_status(native);
        CHECK(status.available == native_risc::host_supports_jit(isa));
        CHECK(status.readiness == (status.available ? Readiness::prototype : Readiness::unavailable));
        CHECK(!status.blockers.empty());
    }
    CHECK(!backend_status({Backend::native, Architecture::aarch64, "riscv64-linux-gnu"}).available);
    Target unknown_triple;
    unknown_triple.backend = Backend::native;
    unknown_triple.triple = "mips-unknown-linux-gnu";
    const BackendStatus unknown = backend_status(unknown_triple);
    CHECK(!unknown.available);
    bool mentions_triple = false;
    for (const std::string& blocker : unknown.blockers) {
        if (blocker.find("target triple") != std::string::npos) mentions_triple = true;
    }
    CHECK(mentions_triple);

    const TargetValidation amd64 = validate_target("x86_64-unknown-linux-gnu");
    CHECK(amd64.recognized);
    CHECK(amd64.architecture == Architecture::amd64);
    CHECK(!amd64.abi.empty() && !amd64.object_format.empty());
    CHECK(validate_target("aarch64-unknown-linux-gnu").architecture == Architecture::aarch64);
    CHECK(validate_target("riscv64-unknown-linux-gnu").architecture == Architecture::riscv64);
    CHECK(validate_target("aarch64-linux-musl").recognized);
    CHECK(validate_target("riscv64-linux-musl").recognized);
    CHECK(!validate_target("mips-unknown-linux-gnu").recognized);
    CHECK(!validate_target("").recognized);
    CHECK(!validate_target("x86_64").recognized);

    const std::string report = backend_report();
    CHECK(report.find("backend=reference_vm available=true") != std::string::npos);
    CHECK(report.find("backend=vmweave available=true readiness=prototype") != std::string::npos);
    CHECK(report.find("lower_to_tape") != std::string::npos);
    CHECK(report.find("blocker: JMP") != std::string::npos);
    CHECK(report.find("generated dispatch") != std::string::npos);
    CHECK(report.find("backend=native available=true readiness=prototype") != std::string::npos);
    CHECK(report.find("native aarch64 available=false") != std::string::npos);
    CHECK(report.find("native riscv64 available=false") != std::string::npos);
}

void check_amd64_emitter() {
    using namespace ccamr::native;
    const std::vector<std::uint8_t> add = {0x48, 0x89, 0xf8, 0x48, 0x01, 0xf0, 0xc3};
    const std::vector<std::uint8_t> sub = {0x48, 0x89, 0xf8, 0x48, 0x29, 0xf0, 0xc3};
    const std::vector<std::uint8_t> mul = {0x48, 0x89, 0xf8, 0x48, 0x0f, 0xaf, 0xc6, 0xc3};
    const std::vector<std::uint8_t> unm = {0x48, 0x89, 0xf8, 0x48, 0xf7, 0xd8, 0xc3};
    CHECK(expected_bytes(Amd64Op::add) == add);
    CHECK(expected_bytes(Amd64Op::sub) == sub);
    CHECK(expected_bytes(Amd64Op::mul) == mul);
    CHECK(expected_bytes(Amd64Op::unm) == unm);
    CHECK(emit_for_opcode(CCAMR_OP_ADD).code == add);
    CHECK(!emit_for_opcode(CCAMR_OP_DIV).supported);
    CHECK(!emit_for_opcode(CCAMR_OP_CALL).supported);
    if (!host_supports_jit()) {
        std::cout << "backend_test: W^X execution unsupported on this host, skipping\n";
        return;
    }
    Execution r = execute_binary(add, INT64_MAX, 1);
    CHECK(r.ran && r.value == INT64_MIN);
    r = execute_binary(sub, INT64_MIN, 1);
    CHECK(r.ran && r.value == INT64_MAX);
    r = execute_binary(mul, INT64_MAX, 2);
    CHECK(r.ran && r.value == -2);
    r = execute_binary(unm, INT64_MIN, 0);
    CHECK(r.ran && r.value == INT64_MIN);
}


// --- tape lowering / ABI tests ---------------------------------------------

// Operand arity per opcode as pinned by vmweave/ccamr_bytecode.lua.
std::vector<std::uint32_t> parse_spec_arity(const std::string& text) {
    std::vector<std::uint32_t> counts;
    const std::size_t start = text.find("local ops = {");
    const std::size_t end = text.find("local flow", start);
    if (start == std::string::npos || end == std::string::npos) return counts;
    const std::string body = text.substr(start, end - start);
    std::size_t i = 0;
    while ((i = body.find('{', i)) != std::string::npos) {
        std::size_t j = i + 1;
        while (j < body.size() && std::isspace(static_cast<unsigned char>(body[j]))) ++j;
        const std::size_t digits = j;
        while (j < body.size() && body[j] >= '0' && body[j] <= '9') ++j;
        if (j == digits) { ++i; continue; }
        while (j < body.size() && (body[j] == ' ' || body[j] == ',')) ++j;
        if (j >= body.size() || body[j] != '"') { ++i; continue; }
        const std::size_t quote = body.find('"', j + 1);
        if (quote == std::string::npos) break;
        const std::size_t operands = body.find('{', quote + 1);
        if (operands == std::string::npos) break;
        const std::size_t close = body.find('}', operands);
        if (close == std::string::npos) break;
        const std::string list = body.substr(operands, close - operands);
        std::uint32_t count = 0;
        for (const char* token : {"\"cell\"", "\"label\""}) {
            std::size_t at = 0;
            while ((at = list.find(token, at)) != std::string::npos) {
                ++count;
                at += std::strlen(token);
            }
        }
        counts.push_back(count);
        i = close + 1;
    }
    return counts;
}

void check_tape_abi_tables() {
    using namespace ccamr::vmweave;
    const std::vector<std::uint32_t> spec = parse_spec_arity(
        read_file(root() + "/vmweave/ccamr_bytecode.lua"));
    CHECK(spec.size() == kOpcodeCount);
    for (std::uint32_t i = 0; i < kOpcodeCount; ++i) {
        CHECK(pinned_operand_count(i) == spec[i]);
        const TapeOperandMap map = tape_operand_map(i);
        CHECK(map.count != 0xff);
        CHECK(map.count == pinned_operand_count(i));
    }
    // ABI 3 carries all four SETLIST operands (a,b,c,aux), so constructors
    // with a trailing multi-result call lower without dropping `aux`.
    CHECK(tape_operand_map(CCAMR_OP_SETLIST).count == 4);
    CHECK(pinned_operand_count(CCAMR_OP_SETLIST) == 4);
    CHECK(tape_operand_map(CCAMR_OP_SAFEPOINT).fields[1] == kFieldAux);
    CHECK(pinned_operand_count(CCAMR_OP_SAFEPOINT) == 2);
    // Names still agree with the generated header through the tape surface.
    const std::vector<std::string> header = parse_header(
        read_file(root() + "/include/ccamr/generated_opcodes.hpp"));
    CHECK(header.size() == kOpcodeCount);
    for (std::uint32_t i = 0; i < kOpcodeCount; ++i)
        CHECK(std::string(opcode_name(i)) == header[i]);
}

bool same_value(const ccamr::Value& a, const ccamr::Value& b) {
    if (std::string(a.type()) != std::string(b.type())) return false;
    const auto& x = a.storage();
    const auto& y = b.storage();
    if (x.index() != y.index()) return false;
    if (const auto* p = std::get_if<std::int64_t>(&x))
        return *p == *std::get_if<std::int64_t>(&y);
    if (const auto* p = std::get_if<double>(&x)) {
        const double q = *std::get_if<double>(&y);
        return std::memcmp(p, &q, sizeof q) == 0;
    }
    if (const auto* p = std::get_if<bool>(&x))
        return *p == *std::get_if<bool>(&y);
    if (const auto* p = std::get_if<std::string>(&x))
        return *p == *std::get_if<std::string>(&y);
    if (const auto* p = std::get_if<ccamr::Object*>(&x))
        return *p == *std::get_if<ccamr::Object*>(&y);
    return true;
}

bool same_tape(const ccamr::vmweave::Tape& a, const ccamr::vmweave::Tape& b) {
    using namespace ccamr::vmweave;
    if (a.abi_version != b.abi_version || a.format_version != b.format_version ||
        a.source_name != b.source_name || a.slot_limit != b.slot_limit ||
        a.main != b.main || a.functions.size() != b.functions.size())
        return false;
    for (std::size_t f = 0; f < a.functions.size(); ++f) {
        const TapePrototype& x = a.functions[f];
        const TapePrototype& y = b.functions[f];
        if (x.name != y.name || x.parent != y.parent ||
            x.num_params != y.num_params || x.num_slots != y.num_slots ||
            x.max_stack != y.max_stack || x.vararg != y.vararg ||
            x.code.size() != y.code.size() || x.constants.size() != y.constants.size() ||
            x.upvalues.size() != y.upvalues.size() ||
            x.safepoints.size() != y.safepoints.size() ||
            x.regions.size() != y.regions.size())
            return false;
        for (std::size_t i = 0; i < x.code.size(); ++i) {
            if (x.code[i].opcode != y.code[i].opcode ||
                x.code[i].operands != y.code[i].operands ||
                x.code[i].span.begin.offset != y.code[i].span.begin.offset ||
                x.code[i].span.end.offset != y.code[i].span.end.offset)
                return false;
        }
        for (std::size_t i = 0; i < x.constants.size(); ++i)
            if (!same_value(x.constants[i], y.constants[i])) return false;
        for (std::size_t i = 0; i < x.upvalues.size(); ++i) {
            if (x.upvalues[i].name != y.upvalues[i].name ||
                x.upvalues[i].source != y.upvalues[i].source ||
                x.upvalues[i].index != y.upvalues[i].index)
                return false;
        }
        for (std::size_t i = 0; i < x.safepoints.size(); ++i) {
            if (x.safepoints[i].pc != y.safepoints[i].pc ||
                x.safepoints[i].root_first != y.safepoints[i].root_first ||
                x.safepoints[i].root_count != y.safepoints[i].root_count)
                return false;
        }
    }
    return true;
}

void check_tape_roundtrip() {
    using namespace ccamr::vmweave;
    const char* sources[] = {
        "return 2 + 3 * 4",
        "local x = 5; if x > 3 then return x * 2 else return 0 end",
        "local s = 0; for i = 1, 5 do s = s + i end; return s",
        "local a = 1; while a < 4 do a = a + 1 end; return a",
        "return 'ab' .. 'cd'",
        "local x = 1; do x = x + 1 end; return x",
        "return -1 >> 1",
        "return true and 5 or 6",
    };
    for (const char* source : sources) {
        const ccamr::Program program = ccamr::compile(source);
        const Tape first = lower_to_tape(program);
        verify_tape(first);
        CHECK(first.abi_version == kTapeAbiVersion);
        CHECK(first.main == program.main);
        CHECK(first.functions.size() == program.functions.size());
        const ccamr::Program back = tape_to_program(first);
        CHECK(back.functions.size() == program.functions.size());
        const Tape second = lower_to_tape(back);
        CHECK(same_tape(first, second));
        // Execution through the tape equals execution through bytecode.
        CHECK(same_value(run_tape(first), run_tape(program)));
        // Constant pools and frame sizes survive the round trip.
        CHECK(first.functions[first.main].num_slots ==
              second.functions[second.main].num_slots);
        CHECK(first.functions[first.main].constants.size() ==
              second.functions[second.main].constants.size());
    }
    // A trailing multi-result call emits SETLIST; ABI 3 carries its four
    // operands, so this lowers, round-trips and executes identically.
    {
        const ccamr::Program program = ccamr::compile(
            "local function f() return 1, 2 end; local t = {0, f()}; return t[2] + t[3]");
        const Tape tape = lower_to_tape(program);
        const ccamr::Program back = tape_to_program(tape);
        CHECK(same_tape(tape, lower_to_tape(back)));
        CHECK(*run_tape(tape).as_integer() == 3);
        CHECK(*run_tape(program).as_integer() == 3);
    }
    // JMP goto/live-local metadata has no tape cell: reject, never drop it.
    ccamr::Program with_jmp = ccamr::compile(
        "local x = 0; while x < 2 do x = x + 1 end; return x");
    bool saw_jmp = false;
    for (ccamr::Prototype& fn : with_jmp.functions)
        for (ccamr::Instruction& in : fn.code)
            if (in.op == CCAMR_OP_JMP && !saw_jmp) { in.b = 1; saw_jmp = true; }
    CHECK(saw_jmp);
    bool rejected = false;
    try {
        (void)lower_to_tape(with_jmp);
    } catch (const ccamr::Error& e) {
        rejected = true;
        CHECK(std::string(e.what()).find("JMP") != std::string::npos);
    }
    CHECK(rejected);
}

void check_tape_malformed() {
    using namespace ccamr::vmweave;
    const Tape good = lower_to_tape(ccamr::compile("return 2 + 3 * 4"));
    auto must_fail = [](const Tape& tape) {
        try { (void)run_tape(tape); }
        catch (const ccamr::Error&) { return true; }
        return false;
    };
    Tape broken = good;
    broken.abi_version = 999;
    CHECK(must_fail(broken));
    broken = good;
    broken.format_version = 999;
    CHECK(must_fail(broken));
    broken = good;
    broken.main = static_cast<std::uint32_t>(broken.functions.size());
    CHECK(must_fail(broken));
    broken = good;
    broken.functions.clear();
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code.clear();
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code[0].opcode = kOpcodeCount;
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code[0].operands[0] = -1;
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code[0].operands[kTapeMaxOperands - 1] = 1;  // past arity
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code[0].opcode = CCAMR_OP_JMP;
    broken.functions[0].code[0].operands = {9999, 0, 0, 0, 0};
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code[0].opcode = CCAMR_OP_LOADK;
    broken.functions[0].code[0].operands = {0, 999, 0, 0, 0};
    CHECK(must_fail(broken));
    broken = good;
    broken.functions[0].code.back().operands[0] = 100000;  // RETURN slot
    CHECK(must_fail(broken));
    const auto rejected_before_dispatch = [](const Tape& tape) {
        TapeStats stats;
        try { (void)run_tape(tape, {}, &stats); }
        catch (const ccamr::Error&) { return stats.steps == 0 && stats.fallbacks == 0; }
        return false;
    };
    broken = good;
    broken.functions[0].code[0].operands[0] = kTapeOpenOperand; // invalid write slot
    CHECK(rejected_before_dispatch(broken));
    broken = good;
    broken.functions[0].code[0].opcode = CCAMR_OP_MOVE; // reads an unassigned slot
    CHECK(rejected_before_dispatch(broken));
    broken = good;
    broken.functions[0].code.back().operands[1] = kTapeOpenOperand; // no producer
    CHECK(rejected_before_dispatch(broken));
    bool rejected_by_verifier = false;
    try { verify_tape(broken); }
    catch (const ccamr::Error&) { rejected_by_verifier = true; }
    CHECK(rejected_by_verifier);
    broken = good;
    broken.functions[0].constants[0] = ccamr::Value(static_cast<ccamr::Object*>(nullptr));
    CHECK(rejected_before_dispatch(broken));
}

void check_generated_tape_dispatch() {
    using namespace ccamr::vmweave;
    const ccamr::Program original = ccamr::compile("local n = 2; return n + 4");
    Tape tape = lower_to_tape(original);
    bool changed = false;
    for (auto& in : tape.functions[tape.main].code) {
        if (in.opcode == CCAMR_OP_ADD) {
            in.opcode = CCAMR_OP_MUL;
            changed = true;
        }
    }
    CHECK(changed);
    TapeStats stats;
    CHECK(same_value(run_tape(tape, {}, &stats), ccamr::Value(std::int64_t(8))));
    CHECK(same_value(run_tape(original), ccamr::Value(std::int64_t(6))));
    CHECK(stats.steps > 0 && stats.path == TapePath::generated_dispatch && stats.fallbacks == 0);
    const std::size_t steps = stats.steps;
    CHECK(same_value(run_tape(tape, {}, &stats), ccamr::Value(std::int64_t(8))));
    CHECK(stats.steps == steps);

    ccamr::Limits limits;
    limits.instructions = 100;
    const Tape loop = lower_to_tape(ccamr::compile("local i = 0; while true do i = i + 1 end"));
    bool exhausted = false;
    try { (void)run_tape(loop, limits, &stats); }
    catch (const ccamr::Error& e) { exhausted = e.category() == ccamr::ErrorCategory::limit; }
    CHECK(exhausted);
    CHECK(stats.steps == limits.instructions && stats.fallbacks == 0);

    Tape safepoints = lower_to_tape(ccamr::compile(
        "local n = 0; while n < 3 do n = n + 1 end; return n"));
    const ccamr::Program projected = tape_to_program(safepoints);
    auto& code = safepoints.functions[safepoints.main].code;
    std::size_t clean_pc = 0;
    for (; clean_pc < code.size(); ++clean_pc) {
        if (code[clean_pc].opcode == CCAMR_OP_SAFEPOINT && code[clean_pc].operands[1] == 1)
            break;
    }
    CHECK(clean_pc < code.size());
    if (clean_pc < code.size()) {
        CHECK(projected.functions[projected.main].code[clean_pc].aux == 1);
        code[clean_pc].operands[1] = 2;
        bool rejected = false;
        try { (void)run_tape(safepoints, {}, &stats); }
        catch (const ccamr::Error&) { rejected = true; }
        CHECK(rejected && stats.steps == 0);
    }

    const ccamr::Program mixed = ccamr::compile(
        "local n = 6; local function value() return n * 7 end; "
        "local f = assert(load('local callback = ...; return callback()')); "
        "return f(value)");
    CHECK(same_value(run_tape(mixed, {}, &stats), ccamr::Value(std::int64_t(42))));
    CHECK(stats.path == TapePath::mixed_dispatch && stats.steps > 0 && stats.fallbacks > 0);
}

void check_tape_differential() {
    using namespace ccamr::vmweave;
    // Growing feasibility corpus. Every entry must be lowerable to a tape and
    // agree with `run()` (value or exact error text). Lowering-level refusals
    // (JMP metadata) are tested separately.
    const char* corpus[] = {
        "return 2 + 3 * 4",
        "return 9223372036854775807 + 1",
        "return 7 // -2",
        "return -7 % 3",
        "return 1 << 70",
        "return -1 >> 1",
        "return 5 & 3 | 8 ~ 1",
        "return 3 > 2",
        "return not false",
        "return #'abcd'",
        "return #({1, 2, 3})",
        "return 'ab' .. 'cd'",
        "return 'a' < 'b'",
        "return 2 ^ 3",
        "return 1/0",
        "return true == 1",
        "return true and 5 or 6",
        "return 1 == 1.0",
        "local x = 5; if x > 3 then return x * 2 else return 0 end",
        "local s = 0; for i = 1, 5 do s = s + i end; return s",
        "local a = 1; while a < 4 do a = a + 1 end; return a",
        "local x = 1; goto done; x = 2; ::done:: return x",
        "local x; return x + 1",
        "return 1 // 0",
        "return 1 % 0",
        "return 'x' + 1",
        "local x; return x < 1",
        "return 1 < 'a'",
        "return 1, 2",
        "return {}",
        "return {1, 2}",
        "local t = {1, 2}; return t[1] + t[2]",
        "local function f() return 1, 2 end; local t = {0, f()}; "
        "return t[2] + t[3]",
        "local t = {}; t.x = 1; return t.x",
        "local t = {x = 1}; t.x = t.x + 1; return t.x",
        "local function f(a, b) return a + b end; return f(2, 3)",
        "local function f(...) return select('#', ...) end; return f(1, 2, 3)",
        "local function mk(x) return function(y) return x + y end end; "
        "return mk(4)(5)",
        "local function mk() local n = 0; return function() n = n + 1; "
        "return n end end; local f = mk(); f(); return f()",
        "local obj = {}; function obj:add(v) return self.base + v end; "
        "obj.base = 10; return obj:add(5)",
        "local mt = {__index = function(_, k) return k * 2 end}; "
        "local t = setmetatable({}, mt); return t[7]",
        "local mt = {__add = function(a, b) return a.v + b.v end}; "
        "local a = setmetatable({v = 2}, mt); return a + setmetatable({v = 3}, mt)",
        "local mt = {__len = function() return 42 end}; return #setmetatable({}, mt)",
        "local mt = {__call = function(self, v) return self.base + v end}; "
        "return setmetatable({base = 7}, mt)(5)",
        "local a, b = 1, 2; a, b = b, a; return a",
        "local function f() return 1, 2, 3 end; local a, b, c = f(); "
        "return a + b + c",
        "local co = coroutine.create(function() coroutine.yield(1); return 2 end); "
        "coroutine.resume(co); return coroutine.resume(co)",
        "return math.floor(3.7)",
        "local x; return #x",
        "error('boom')",
    };
    std::size_t compared = 0, mismatches = 0;
    for (const char* source : corpus) {
        std::string ref;
        bool ref_threw = false;
        ccamr::Value ref_value;
        try { ref_value = ccamr::run(source); ref = ref_value.type(); }
        catch (const ccamr::Error& e) { ref_threw = true; ref = e.what(); }
        std::string tape;
        bool tape_threw = false;
        ccamr::Value tape_value;
        TapeStats stats;
        try {
            tape_value = run_tape(lower_to_tape(ccamr::compile(source)), {}, &stats);
            tape = tape_value.type();
        } catch (const ccamr::Error& e) { tape_threw = true; tape = e.what(); }
        ++compared;
        const bool agree = ref_threw == tape_threw &&
            (ref_threw ? ref == tape : same_value(ref_value, tape_value));
        if (!agree) {
            ++mismatches;
            std::cerr << "DIFF " << source << "\n  ref: " << ref
                      << "\n  tape: " << tape << "\n";
        }
        CHECK(agree);
        CHECK(stats.path == TapePath::generated_dispatch && stats.fallbacks == 0);
        CHECK(stats.steps > 0);
    }
    CHECK(mismatches == 0);
    std::cout << "tape differential: " << compared
              << " programs compared against run(), " << mismatches
              << " mismatches\n";
}
} // namespace

int main() {
    check_opcode_agreement();
    check_vmweave_cli();
    check_value_abi();
    check_wrapping_integers();
    check_tape_runtime();
    check_tape_managed_execution();
    check_tape_abi_tables();
    check_tape_roundtrip();
    check_tape_malformed();
    check_generated_tape_dispatch();
    check_tape_differential();
    check_backend_status();
    check_amd64_emitter();
    if (failures != 0) {
        std::cerr << "backend tests failed: " << failures << " check(s)\n";
        return 1;
    }
    std::cout << "backend tests passed\n";
    return 0;
}
