#include <MLVM/backend/limestone/bridge.hpp>

#include "../../../../../limestone/tests/test.hpp"
#include <metacode/machine-ir/bridge.hpp>

namespace {

namespace bridge = mlvm::backend::limestone;
using namespace limestone;
using Code = Error::Code;

const std::vector<bridge::ScalarInstruction> arithmetic{
    {90, "const", "i64", {}, -2, "input:1:1"},
    {7, "const", "i64", {}, 20, {}},
    {15, "sub", "i64", {7, 90}, {}, {}},
    {11, "mul", "i64", {15, 15}, {}, {}},
    {30, "add", "i64", {11, 90}, {}, {}},
    {0, "ret", "", {30}, {}, {}},
};

metacode::Architecture virtual_target() {
    return take(metacode::parse_isa(R"isa(
        arch virtual_scalar { word_size=64; addr_size=64; endian=little; }
        op VCONST {
            latency=0;
            tooling={instruction_selection={selection_tree="const():i64";};};
        }
        op VADD {
            latency=1;
            tooling={instruction_selection={selection_tree="add(?a:i64,?b:i64):i64";};};
        }
        op VSUB {
            latency=1;
            tooling={instruction_selection={selection_tree="sub(?a:i64,?b:i64):i64";};};
        }
        op VMUL {
            latency=2;
            tooling={instruction_selection={selection_tree="mul(?a:i64,?b:i64):i64";};};
        }
        op VRET {
            latency=0; control_flow=return; terminator=true;
            tooling={instruction_selection={selection_tree="ret(?v:i64)";side_effects=true;};};
        }
    )isa", "virtual-scalar.isa"));
}

void selection() {
    auto graph = take(bridge::lower_scalar(arithmetic));
    CHECK(graph.outputs == std::vector<uint32_t>{30});
    CHECK(graph.nodes.front().origin == "input:1:1");
    CHECK(graph.nodes.back().control == schedrow::ControlFlow::Return);
    CHECK(graph.nodes.back().terminator && !graph.nodes.back().produces_value);

    auto target = virtual_target();
    CHECK(target.registers.empty());
    PipelineOptions options;
    for (auto selector : {SelectionStrategy::Global, SelectionStrategy::Greedy,
                          SelectionStrategy::BURS}) {
        options.selector = selector;
        auto module = take(bridge::compile_scalar(arithmetic, target, options));
        CHECK(!module.encoded && !module.allocation);
        CHECK(module.allocation_problem.classes.empty());
        CHECK(module.target == "virtual_scalar");
        CHECK(module.selected.instructions.size() == arithmetic.size());
        CHECK(module.scheduled.size() == arithmetic.size() && module.order.back() == 0);
        CHECK(module.selected.instructions.front().immediates.front().second == -2);
        CHECK(module.selected.instructions.front().origin.find("input:1:1") != std::string::npos);
        CHECK(module.selected.instructions[2].opcode == "VSUB");
        CHECK(module.selected.instructions[2].uses == (std::vector<uint32_t>{7, 90}));
        CHECK(module.selected.instructions[3].opcode == "VMUL");
        CHECK(module.selected.instructions[3].uses == (std::vector<uint32_t>{15, 15}));
        CHECK(module.selected.instructions.back().opcode == "VRET");
        auto exchange = take(machineir_bridge::deserialize(module.machine_ir_exchange));
        CHECK(exchange.outputs == graph.outputs && !exchange.allocation);
    }

    options.allocate = true;
    fails(bridge::compile_scalar(arithmetic, target, options), Code::Unsupported);
    options.allocate = false;
    options.encode = true;
    fails(bridge::compile_scalar(arithmetic, target, options), Code::Unsupported);
    options.encode = false;
    options.trace_execution = true;
    fails(bridge::compile_scalar(arithmetic, target, options), Code::Unsupported);
    options.trace_execution = false;
    std::erase_if(target.operations, [](const auto& operation) { return operation.name == "VADD"; });
    for (auto selector : {SelectionStrategy::Global, SelectionStrategy::BURS}) {
        options.selector = selector;
        fails(bridge::compile_scalar(arithmetic, target, options), Code::Unsatisfiable);
    }
}

void native_slice(const char* isa_path) {
    auto target = take(metacode::load_isa_file(isa_path));
    std::vector<bridge::ScalarInstruction> block{
        {4, "const", "i64", {}, -42, {}},
        {2, "ret", "", {4}, {}, {}},
    };
    PipelineOptions options;
    options.allocate = options.encode = true;
    for (auto selector : {SelectionStrategy::Global, SelectionStrategy::BURS}) {
        options.selector = selector;
        auto module = take(bridge::compile_scalar(block, target, options));
        CHECK(module.allocation && module.allocation->spilled.empty());
        take(regtl::verify(module.allocation_problem, *module.allocation));
        CHECK(module.allocation_problem.ranges.size() == 1);
        CHECK(module.allocation_problem.ranges[0].constraint.fixed == module.allocation->regs.at(4));
        CHECK(module.encoded && module.encoded->bytes ==
            (std::vector<uint8_t>{0x48, 0xc7, 0xc0, 0xd6, 0xff, 0xff, 0xff, 0xc3}));
        CHECK(module.encoded->relocations.empty());
        block.front().immediate = INT64_C(2147483648);
        fails(bridge::compile_scalar(block, target, options), Code::Unsatisfiable);
        block.front().immediate = -42;
    }
}

void diagnostics() {
    fails(bridge::lower_scalar({}), Code::InvalidArgument);
    fails(bridge::lower_scalar(std::span(arithmetic).first(5)), Code::InvalidArgument);
    auto block = arithmetic;
    block[0].type = "f64";
    auto wrong_type = bridge::lower_scalar(block);
    fails(wrong_type, Code::Unsupported);
    CHECK(wrong_type.error().message.find("input:1:1: %90 const: expected i64") != std::string::npos);
    fails(bridge::compile_scalar(block, {}), Code::Unsupported);
    block = arithmetic;
    block[1].id = 90;
    fails(bridge::lower_scalar(block), Code::Conflict);
    block = arithmetic;
    block[2].operands[0] = 11;
    fails(bridge::lower_scalar(block), Code::InvalidArgument);
    block = arithmetic;
    block[2].operands.pop_back();
    fails(bridge::lower_scalar(block), Code::InvalidArgument);
    block = arithmetic;
    block[2].opcode = "load";
    fails(bridge::lower_scalar(block), Code::Unsupported);
    block = arithmetic;
    block[0].immediate.reset();
    fails(bridge::lower_scalar(block), Code::InvalidArgument);
    block = arithmetic;
    block[2].immediate = 1;
    fails(bridge::lower_scalar(block), Code::InvalidArgument);
    block = arithmetic;
    block.back().type = "i64";
    fails(bridge::lower_scalar(block), Code::InvalidArgument);
    block = arithmetic;
    std::swap(block[4], block[5]);
    fails(bridge::lower_scalar(block), Code::InvalidArgument);
}

void shared_block()
{
    namespace scalar = mlvm::ir::scalar;
    scalar::Block block;
    block.append({1, "const", scalar::Type::i64, {}, int64_t{42}, "scalar.ir:1"});
    block.append({2, "ret", scalar::Type::none, {1}, {}, "scalar.ir:2"});
    const auto graph = take(bridge::lower_block(block));
    CHECK(graph.nodes.size() == 2);
    CHECK(graph.nodes[0].origin == "scalar.ir:1");
    CHECK(graph.nodes[0].constant == 42);
    CHECK(graph.outputs == std::vector<uint32_t>{1});

    scalar::Block float_block;
    float_block.append({1, "const", scalar::Type::f64, {}, 42.0, {}});
    float_block.append({2, "ret", scalar::Type::none, {1}, {}, {}});
    fails(bridge::lower_block(float_block), Code::Unsupported);
}

} // namespace

int main(int argc, char** argv) {
    return test_main([&] {
        CHECK(argc == 2);
        selection();
        native_slice(argv[1]);
        diagnostics();
        shared_block();
    });
}
