/** @file tests/test_native.cpp
 *  @brief Native pipeline tests: JIT bytes, bundle round-trip, execution.
 */
#include "Jiterati.hpp"
#include "Jiterati-Bytecode.hpp"
#include "Jiterati-JIT.hpp"
#include "Jiterati-Native.hpp"
#include "BE/AMD64/Backend.hpp"
#include "IR/ICompiler.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#define CHECK(cond) do { \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL: %s at line %d\n", #cond, __LINE__); \
        std::exit(1); \
    } \
} while (0)

namespace {

namespace fs = std::filesystem;

std::string temp_name(std::string const& stem) {
    static unsigned n = 0;
    return (fs::temp_directory_path() /
            (stem + "-" + std::to_string(++n) + ".tmp"))
        .string();
}

void test_code_size() {
    jiterati::Module module("native_bytes");
    jiterati::Function* fn = module.create_function<int(int, int)>("add2");
    jiterati::Block* entry = fn->create_block("entry");
    entry->ret(entry->add(entry->arg(0), entry->arg(1)));
    jiterati::be::AMD64Backend backend;
    auto compiled = backend.compile_function(*fn);
    CHECK(compiled->code_size() == 5);
    CHECK(compiled->size() >= 5);
    auto bytes = jiterati::native::compile_to_bytes(*fn, backend);
    CHECK(bytes.size() == 5);
    CHECK(bytes[0] == 0x89 && bytes[4] == 0xc3);
}

void test_execute_round_trip() {
    jiterati::Module module("native_exec");
    jiterati::Function* fn = module.create_function<int(int, int)>("add2");
    jiterati::Block* entry = fn->create_block("entry");
    entry->ret(entry->add(entry->arg(0), entry->arg(1)));
    auto image = jiterati::bytecode::BytecodeModule::from_module(module, "amd64");
    jiterati::be::AMD64Backend backend;
    image.functions.front().code = jiterati::native::compile_to_bytes(*fn, backend);
    CHECK(jiterati::bytecode::execute(image, "add2", {3, 4}) == 7);
    CHECK(jiterati::bytecode::execute(image, "add2", {-10, 5}) == -5);
    bool threw = false;
    try {
        jiterati::bytecode::execute(image, "missing", {});
    } catch (...) {
        threw = true;
    }
    CHECK(threw);
    // Save / load / bundle / load preserves the executable payload.
    std::string jbc = temp_name("native");
    std::string run = temp_name("native") + ".run";
    jiterati::bytecode::save(image, jbc);
    jiterati::bytecode::bundle_file(jbc, run);
    CHECK(jiterati::bytecode::is_bundle(run));
    auto reloaded = jiterati::bytecode::load(run);
    CHECK(reloaded.functions.size() == 1);
    CHECK(jiterati::bytecode::execute(reloaded, "add2", {20, 22}) == 42);
    {
        std::ifstream head(run, std::ios::binary);
        std::string first(2, '\0');
        head.read(first.data(), 2);
        CHECK(first == "#!");
    }
    std::error_code ec;
    fs::remove(jbc, ec);
    fs::remove(run, ec);
}

void test_native_helpers() {
    // GAS translation of Jiterati Intel-syntax assembly.
    std::string gas = jiterati::native::to_gas("global add\nadd:\n  ret\n", "amd64");
    CHECK(gas.find(".globl add") != std::string::npos);
    CHECK(gas.find(".intel_syntax noprefix") != std::string::npos);
    // Unknown targets degrade to a descriptive log, never a crash.
    auto report = jiterati::native::assemble_text("no-such-target", "ret");
    CHECK(!report.ok);
    CHECK(!report.log.empty());
    // ELF .text extraction rejects non-ELF input.
    CHECK(jiterati::native::extract_text_section({0x00, 0x01}).empty());
#if !defined(_WIN32)
    auto ok = jiterati::native::run_file("/bin/true");
    CHECK(ok.exit_code == 0);
    auto fail = jiterati::native::run_file("/bin/false");
    CHECK(fail.exit_code != 0);
    auto echo = jiterati::native::run_file("/bin/echo", {"hello-native"});
    CHECK(echo.exit_code == 0);
    CHECK(echo.output.find("hello-native") != std::string::npos);
#endif
}

void test_typed_bytecode() {
#if defined(__x86_64__) || defined(_M_X64)
    using namespace jiterati;
    Module module("typed_bc");
    auto* fn = module.create_function<std::int64_t(std::int64_t, std::int32_t, std::int64_t)>("sum");
    auto* block = fn->create_block("entry");
    auto middle = block->sext(Type::i64(), block->arg(1));
    auto first = block->add(block->arg(0), middle);
    block->ret(block->add(first, block->arg(2)));
    auto image = bytecode::BytecodeModule::from_module(module, "amd64");
    auto backend = jit::make_backend("amd64");
    image.functions[0].code = native::compile_to_bytes(*fn, *backend);
    auto call = [&] { return bytecode::execute(image, "sum", {INT64_C(0x100000005), -20, 1}); };
    CHECK(call() == INT64_C(0xfffffff2));
    image.functions[0].ir_text = "fn sum(a: i64, b: i32, c: i64) -> i64 = 0\n";
    CHECK(call() == INT64_C(0xfffffff2));
    bool rejected = false;
    try { bytecode::execute(image, "sum", {10, 20}); }
    catch (std::runtime_error const&) { rejected = true; }
    CHECK(rejected);
#endif
}

void test_machine_pipeline() {
    using namespace jiterati;
    auto defaults = be::find_backend_pipeline("amd64");
    CHECK(defaults && defaults->emit_assembly && defaults->emit_executable);
    auto pipeline = *defaults;
    pipeline.select_instructions = [select = defaults->select_instructions](MachineFunction& machine) {
        select(machine);
        auto& binary = machine.blocks.front().instructions.front();
        CHECK(binary.opcode == "add" && binary.operands[0].is_def);
        CHECK(binary.operands[1].kind == MachineOperandKind::Parameter);
        binary.opcode = "sub";
    };
    pipeline.schedule_instructions = [](MachineFunction& machine) {
        auto& instructions = machine.blocks.front().instructions;
        CHECK(instructions.front().opcode == "sub");
        MachineInstruction nop;
        nop.opcode = "nop";
        instructions.insert(instructions.begin(), nop);
    };
    pipeline.allocate_registers = [allocate = defaults->allocate_registers](MachineFunction& machine) {
        CHECK(machine.blocks.front().instructions.front().opcode == "nop");
        allocate(machine);
        auto const& result = machine.blocks.front().instructions[1].operands.front();
        machine.stack_size += 16;
        machine.allocations.at(result.key()).stack_offset = -static_cast<std::int32_t>(machine.stack_size);
    };
    CHECK(be::register_backend("test-machine-pipeline", pipeline));
    CHECK(!be::register_backend("test-machine-pipeline", pipeline));
    CHECK(!be::register_backend("amd64", pipeline));

    auto source = ir::parse_terse_module("terse module test\nfn sub(x: i64, y: i64) -> i64 = (+ x y)\n");
    auto compiler = ir::create_ir_compiler("test-machine-pipeline");
    CHECK(source && compiler);
    auto output = compiler->compile(*source);
    CHECK(output.ok());
    CHECK(output.text.find("nop\n") != std::string::npos);
    CHECK(output.text.find("sub rax, rcx") != std::string::npos);
    CHECK(output.text.find("qword ptr [rbp - 48]") != std::string::npos);

#if defined(__x86_64__) || defined(_M_X64)
    Module module("sdk");
    auto* fn = module.create_function<std::int64_t(std::int64_t, std::int64_t)>("sub");
    auto* entry = fn->create_block("entry");
    entry->ret(entry->add(entry->arg(0), entry->arg(1)));
    auto fn_code = jit::compile_callable<std::int64_t(std::int64_t, std::int64_t)>(*fn, "test-machine-pipeline");
    CHECK(fn_code(57, 15) == 42);
#endif
}

void test_native_machine_ir_cfg() {
#if defined(__x86_64__) || defined(_M_X64)
    using namespace jiterati;
    using Word = std::uint64_t;
    Module module("frame");
    auto* fn = module.create_function<Word(Word*)>("update_frame");
    auto* entry = fn->create_block("entry");
    auto* exit = fn->create_block("side_exit");
    auto* update = fn->create_block("update");
    auto first = entry->load(Type::i64(), entry->arg(0));
    auto ptr = entry->ptrtoint(Type::i64(), entry->arg(0));
    auto nonzero = entry->icmp_ne(first, fn->const_i64(0));
    entry->cond_br(nonzero, update, exit);
    exit->ret(fn->const_i64(0));
    auto second = update->inttoptr(update->add(ptr, fn->const_i64(sizeof(Word))));
    auto contents = update->load(Type::i64(), second);
    auto difference = update->sub(contents, first);
    auto product = update->mul(difference, fn->const_i64(2));
    auto result = update->bitwise_xor(product, fn->const_i64(7));
    update->store(second, result);
    update->ret(update->zext(Type::i64(), nonzero));

    auto machine = lower_to_machine_ir(*fn);
    CHECK(machine.blocks[0].successors[0] == machine.blocks[2].id);
    CHECK(machine.blocks[0].instructions.back().operands[1].kind == MachineOperandKind::Block);
    auto callable = jit::compile_callable<Word(Word*)>(*fn);
    Word entered[] = {3, 10};
    CHECK(callable(entered) == 1 && entered[1] == (14 ^ 7));
    Word exited[] = {0, 10};
    CHECK(callable(exited) == 0 && exited[1] == 10);
#endif
}

void test_machine_ir_phi_layout() {
    using namespace jiterati;
    Module module("core");
    auto* fn = module.create_function<std::int64_t(std::int64_t)>("phi");
    auto* entry = fn->create_block("entry");
    auto* merge = fn->create_block("merge");
    entry->br(merge);
    merge->ret(merge->phi(Type::i64(), {{entry, entry->arg(0)}}));

    ir::TACModule tac{"tac", {}};
    auto& function = tac.add_function("phi", ir::Type::i64(), {{"arg", ir::Type::i64()}});
    auto input_id = function.add_block("entry").id;
    auto merge_id = function.add_block("merge").id;
    ir::TACInstruction phi;
    phi.opcode = ir::TACOpcode::Phi;
    phi.type = ir::Type::i64();
    phi.result = function.make_temp(phi.type);
    phi.targets = {input_id};
    phi.operands = {ir::TACValue::parameter(0, phi.type)};
    function.append(merge_id, std::move(phi));
    for (auto const& machine : {lower_to_machine_ir(*fn), lower_to_machine_ir(function)}) {
        auto const& operands = machine.blocks[1].instructions[0].operands;
        CHECK(operands.size() == 3 && operands[0].is_def);
        CHECK(operands[1].kind == MachineOperandKind::Block && operands[1].index == machine.blocks[0].id);
        CHECK(operands[2].kind == MachineOperandKind::Parameter && operands[2].index == 0);
    }
}

void test_backend_phi_copies() {
    using namespace jiterati;
    Module module("parallel_phi");
    auto* fn = module.create_function<std::int64_t(std::int64_t, std::int64_t, std::int64_t)>("swap_loop");
    auto* entry = fn->create_block("entry");
    auto* loop = fn->create_block("loop");
    auto* exit = fn->create_block("exit");
    auto zero = fn->const_i64(0);
    auto one = fn->const_i64(1);
    entry->br(loop);
    auto a = loop->phi(Type::i64(), {{entry, entry->arg(0)}, {loop, zero}});
    auto b = loop->phi(Type::i64(), {{entry, entry->arg(1)}, {loop, zero}});
    auto count = loop->phi(Type::i64(), {{entry, entry->arg(2)}, {loop, zero}});
    auto next = loop->sub(count, one);
    fn->instruction_by_id(a.vreg_index())->set_operand(3, b);
    fn->instruction_by_id(b.vreg_index())->set_operand(3, a);
    fn->instruction_by_id(count.vreg_index())->set_operand(3, next);
    loop->cond_br(loop->icmp_ne(next, zero), loop, exit);
    exit->ret(b);

    std::pair<std::string_view, std::string_view> const targets[] = {
        {"amd64", "je "}, {"aarch64", "cbz "}, {"rv64", "beqz "}, {"wasm", "(loop $dispatch"},
    };
    for (auto const& [target, branch] : targets) {
        auto backend = jit::make_backend(target);
        auto assembly = backend->emit_assembly(*fn);
        CHECK(assembly.find("swap_loop") != std::string::npos);
        CHECK(assembly.find(branch) != std::string::npos);
    }
#if defined(__x86_64__) || defined(_M_X64)
    auto native = jit::compile_callable<std::int64_t(std::int64_t, std::int64_t, std::int64_t)>(*fn);
    CHECK(native(40, 2, 1) == 2);
    CHECK(native(40, 2, 2) == 40);
    CHECK(native(40, 2, 3) == 2);
#endif
}

void test_native_link() {
#if defined(__linux__) && defined(__x86_64__)
    if (!jiterati::native::have_system_toolchain()) return;
    auto source = jiterati::ir::parse_terse_module(
        "terse module main\nfn start() -> i64 = (answer)\nfn answer() -> i64 = 42\n");
    auto compiler = jiterati::ir::create_ir_compiler("amd64");
    CHECK(source && compiler);
    auto output = compiler->compile(*source);
    CHECK(output.ok());
    auto object = jiterati::native::assemble_object("amd64", output.text);
    CHECK(object.is_relocatable_object());
    CHECK(!jiterati::native::assemble_object("not-a-target", output.text).ok);
    auto file = temp_name("native_link");
    jiterati::native::write_file(file, jiterati::native::link_amd64_program(output.text), true);
    auto report = jiterati::native::run_file(file);
    std::error_code error;
    fs::remove(file, error);
    CHECK(report.exit_code == 42);
#endif
}

} // namespace

int main() {
    test_code_size();
    test_execute_round_trip();
    test_native_helpers();
    test_typed_bytecode();
    test_machine_pipeline();
    test_native_machine_ir_cfg();
    test_machine_ir_phi_layout();
    test_backend_phi_copies();
    test_native_link();
    std::printf("test_native passed\n");
    return 0;
}
