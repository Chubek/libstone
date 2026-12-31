#include "MLVM/ir/compiler.h"

#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <string_view>
#include <utility>

namespace {

using Tree = std::unique_ptr<mlvm_k_value, decltype(&mlvm_k_free)>;

void check(bool condition, const char *description)
{
    if (!condition) {
        std::cerr << description << '\n';
        std::exit(EXIT_FAILURE);
    }
}

Tree own(mlvm_k_value *value)
{
    check(value != nullptr, "expected an owned tree");
    return Tree(value, mlvm_k_free);
}

const mlvm_k_value *field(const mlvm_k_value *tree, const char *key)
{
    const auto *value = mlvm_k_get(tree, key);
    check(value != nullptr, key);
    return value;
}

bool equals(const mlvm_k_value *value, std::string_view expected)
{
    return value->kind == MLVM_K_STRING && value->as.string == expected;
}

bool contains(const mlvm_k_value *array, std::string_view expected)
{
    for (size_t i = 0; i < array->as.array.len; ++i)
        if (equals(array->as.array.items[i], expected))
            return true;
    return false;
}

mlvm_k_value *str_array(std::initializer_list<const char *> values)
{
    auto result = own(mlvm_k_new(MLVM_K_ARRAY));
    for (auto value : values)
        check(mlvm_k_push(result.get(), mlvm_k_string(value)), "append string");
    return result.release();
}

void set(mlvm_k_value *tree, const char *key, mlvm_k_value *value)
{
    check(mlvm_k_put(tree, key, value), key);
}

Tree options(const char *operation)
{
    auto value = own(mlvm_k_new(MLVM_K_OBJECT));
    set(value.get(), "operation", mlvm_k_string(operation));
    return value;
}

const mlvm_k_value *result_value(const Tree &envelope)
{
    const auto *result = field(envelope.get(), "result");
    check(equals(field(result, "status"), "ok"), "expected successful kernel run");
    return field(result, "value");
}

void expect_error(const Tree &envelope, std::string_view code)
{
    const auto *result = field(envelope.get(), "result");
    if (!equals(field(result, "status"), "error")) {
        std::cerr << field(envelope.get(), "kernel")->as.string << '/'
                  << field(result, "operation")->as.string << ": expected " << code << '\n';
        std::exit(EXIT_FAILURE);
    }
    const auto *diagnostics = field(result, "diagnostics");
    check(diagnostics->kind == MLVM_K_ARRAY && diagnostics->as.array.len == 1,
          "expected one error diagnostic");
    check(equals(field(diagnostics->as.array.items[0], "code"), code), "unexpected diagnostic code");
}

} // namespace

int main()
{
    const auto *entry = mlvm_ilkern_core_il_module_entry();
    check(entry == mlvm_catalog_find("ilkern.core.il_module"), "ILKERN entry is missing from MLVM catalog");
    const auto advertisement = own(mlvm_catalog_advertisement(entry));
    check(equals(field(field(advertisement.get(), "metadata"), "layer"), "ilkern"),
          "wrong layer in advertisement");

    auto payload = own(mlvm_k_new(MLVM_K_OBJECT));
    set(payload.get(), "name", mlvm_k_string("demo"));
    const auto module = own(mlvm_ilkern_run(entry->name, payload.get(), nullptr));
    const auto *record = field(result_value(module), "module");
    check(equals(field(record, "name"), "demo"), "module name was lost");
    check(field(record, "functions")->kind == MLVM_K_ARRAY, "module defaults were lost");
    check(!mlvm_k_get(payload.get(), "functions"), "module construction mutated caller input");

    auto input = own(mlvm_k_new(MLVM_K_OBJECT));
    auto rules = own(mlvm_k_new(MLVM_K_OBJECT));
    set(rules.get(), "old", mlvm_k_string("renamed"));
    set(input.get(), "rules", rules.release());
    auto term = own(mlvm_k_new(MLVM_K_OBJECT));
    set(term.get(), "kind", mlvm_k_string("Identifier"));
    set(term.get(), "name", mlvm_k_string("old"));
    set(input.get(), "term", term.release());

    auto stages = own(mlvm_k_new(MLVM_K_ARRAY));
    check(mlvm_k_push(stages.get(), mlvm_k_string("domainlet.ilkern.frontend.rewrite_import")),
          "append rewrite stage");
    check(mlvm_k_push(stages.get(), mlvm_k_string("ilkern.frontend.semantic_import")),
          "append semantic stage");
    auto pipeline = own(mlvm_k_new(MLVM_K_OBJECT));
    set(pipeline.get(), "stages", stages.release());
    set(pipeline.get(), "data", input.release());
    set(payload.get(), "data", pipeline.release());
    const auto composed = own(mlvm_ilkern_run("ilkern.compose.pipeline", payload.get(), nullptr));
    const auto *value = result_value(composed);
    check(field(value, "stages")->as.array.len == 2, "pipeline did not run both stages");
    const auto *symbols = field(field(value, "data"), "symbol_table");
    check(symbols->as.array.len == 1 &&
          equals(field(symbols->as.array.items[0], "name"), "renamed"), "pipeline lost stage output");

    auto operation = options("resolve_virtual");
    auto class_payload = own(mlvm_k_new(MLVM_K_OBJECT));
    auto classes = own(mlvm_k_new(MLVM_K_OBJECT));
    auto class_record = own(mlvm_k_new(MLVM_K_OBJECT));
    auto methods = own(mlvm_k_new(MLVM_K_OBJECT));
    set(methods.get(), "draw", mlvm_k_string("Sprite.draw"));
    set(class_record.get(), "methods", methods.release());
    set(classes.get(), "Sprite", class_record.release());
    set(class_payload.get(), "classes", classes.release());
    set(class_payload.get(), "receiver", mlvm_k_string("Sprite"));
    set(class_payload.get(), "method", mlvm_k_string("draw"));
    const auto forwarded = own(mlvm_ilkern_run("ilkern.runtime", class_payload.get(), operation.get()));
    check(equals(field(result_value(forwarded), "routed_kernel"),
                 "domainlet.langsys.runtime.dyn_dispatch"), "aggregate resolved the wrong LANGSYS kernel");
    check(equals(field(result_value(forwarded), "value"), "Sprite.draw"), "forward did not resolve the method");

    auto failing_stages = own(mlvm_k_new(MLVM_K_ARRAY));
    check(mlvm_k_push(failing_stages.get(), mlvm_k_string("ilkern.core.il_module")), "append module stage");
    auto invalid_stage = own(mlvm_k_new(MLVM_K_OBJECT));
    auto invalid_stage_options = options("not_a_pass");
    set(invalid_stage.get(), "module", mlvm_k_string("langsys.optimization.strength_reduction"));
    set(invalid_stage.get(), "options", invalid_stage_options.release());
    check(mlvm_k_push(failing_stages.get(), invalid_stage.release()), "append invalid stage");
    check(mlvm_k_push(failing_stages.get(), mlvm_k_string("unused.stage")), "append skipped stage");
    auto failing_pipeline = own(mlvm_k_new(MLVM_K_OBJECT));
    set(failing_pipeline.get(), "stages", failing_stages.release());
    const auto failed = own(mlvm_ilkern_run("ilkern.compose.pipeline", failing_pipeline.get(), nullptr));
    expect_error(failed, "unsupported-operation");
    const auto *failed_value = field(field(failed.get(), "result"), "value");
    check(!field(failed_value, "composed")->as.boolean, "failed pipeline reported success");
    check(field(field(failed_value, "data"), "module")->kind == MLVM_K_OBJECT, "pipeline lost last good output");
    const auto *trace = field(failed_value, "stages");
    check(trace->as.array.len == 2, "pipeline should stop at the failing stage");
    check(equals(field(trace->as.array.items[0], "status"), "ok") &&
          equals(field(trace->as.array.items[1], "status"), "error"), "pipeline trace was not truthful");
    check(equals(field(trace->as.array.items[1], "operation"), "not_a_pass"), "failed operation was lost");

    auto lowering_rule = own(mlvm_k_new(MLVM_K_OBJECT));
    set(lowering_rule.get(), "lower_to", mlvm_k_string("arith.add"));
    auto operations = own(mlvm_k_new(MLVM_K_OBJECT));
    set(operations.get(), "example.add", lowering_rule.release());
    auto dialect = own(mlvm_k_new(MLVM_K_OBJECT));
    set(dialect.get(), "operations", operations.release());
    auto dialect_payload = own(mlvm_k_new(MLVM_K_OBJECT));
    auto dialect_operation = own(mlvm_k_new(MLVM_K_OBJECT));
    set(dialect_operation.get(), "op", mlvm_k_string("example.add"));
    set(dialect_operation.get(), "result", mlvm_k_string("%1"));
    set(dialect_payload.get(), "data", dialect.release());
    set(dialect_payload.get(), "operation", dialect_operation.release());
    operation = options("lower_operation");
    const auto lowered = own(mlvm_ilkern_run("ilkern.core.il_dialect", dialect_payload.get(), operation.get()));
    const auto *lowered_record = field(result_value(lowered), "operation");
    check(equals(field(lowered_record, "op"), "arith.add") &&
          equals(field(lowered_record, "result"), "%1"), "lowering did not preserve the operation payload");
    auto missing_rule = own(mlvm_k_new(MLVM_K_OBJECT));
    set(missing_rule.get(), "op", mlvm_k_string("example.missing"));
    set(dialect_payload.get(), "operation", missing_rule.release());
    expect_error(own(mlvm_ilkern_run("ilkern.core.il_dialect", dialect_payload.get(), operation.get())),
                 "unimplemented-operation");

    operation = options("version_dialect");
    const auto versioned = own(mlvm_ilkern_run("ilkern.dialects.dialect_evolution",
                                              dialect_payload.get(), operation.get()));
    const auto *handshake = field(result_value(versioned), "langsys");
    check(equals(field(handshake, "status"), "ok") &&
          equals(field(field(handshake, "value"), "version"), "1.0.0"),
          "LANGSYS version handshake did not advertise the dialect version");

    constexpr char script_bridge[] = "ilkern.metaprog.script_bridge";
    operation = options("describe_bridge");
    const auto described = own(mlvm_ilkern_run(script_bridge, nullptr, operation.get()));
    const auto *languages = field(result_value(described), "languages");
    auto script = own(mlvm_k_new(MLVM_K_OBJECT));
    set(script.get(), "code", mlvm_k_string(
        "local n = 0; for i = 1, 4 do n = n + i end\n"
        "ldomil.define('limit', n)\nldomil.emit_string('a,b', true)\nldomil.emit_bytes({1, 2,})\n"
        "ldomil.emit_u64(42)"));
    const auto metaprogram = own(mlvm_ilkern_run("ilkern.metaprog.lua_bridge", script.get(), nullptr));
    bool ccamr = false;
    for (size_t i = 0; i < languages->as.array.len; ++i)
        ccamr = ccamr || equals(languages->as.array.items[i], "ccamr");
    if (ccamr) {
        const auto *script_result = result_value(metaprogram);
        check(equals(field(script_result, "engine"), "extens1bl"), "metaprogram did not use Extens1bl");
        check(field(field(script_result, "symbols"), "limit")->as.integer == 10, "computed symbol was lost");
        const auto *emitted = field(script_result, "emitted");
        check(emitted->as.array.len == 3 && equals(emitted->as.array.items[0], ".asciiz \"a,b\"") &&
              equals(emitted->as.array.items[1], ".byte 1, 2") &&
              equals(emitted->as.array.items[2], ".u64 42"), "script emitted incorrect assembly");

        auto source = own(mlvm_k_new(MLVM_K_OBJECT));
        set(source.get(), "source", mlvm_k_string(".text\n.script ccamr\n"
            "extens1bl('ldomil.define_i64', 'width', 6 * 7)\n"
            "extens1bl('ldomil.emit_bytes', {4, 2})\n.end\n.data\n"));
        const auto imported = own(mlvm_ilkern_run("ilkern.frontend.directive_import", source.get(), nullptr));
        const auto *expanded = result_value(imported);
        check(equals(field(expanded, "source"), ".text\n.byte 4, 2\n.data\n"), "script block did not expand");
        check(field(field(expanded, "symbols"), "width")->as.integer == 42, "expansion lost symbol");
        set(source.get(), "source", mlvm_k_string(".script ccamr\nreturn 42\n"));
        expect_error(own(mlvm_ilkern_run("ilkern.frontend.directive_import", source.get(), nullptr)), "invalid-input");
        set(script.get(), "code", mlvm_k_string("extens1bl('ldomil.emit_bytes', {256})"));
        expect_error(own(mlvm_ilkern_run(script_bridge, script.get(), nullptr)), "invalid-input");
    } else {
        expect_error(metaprogram, "unimplemented-operation");
    }

    auto scop = own(mlvm_k_new(MLVM_K_OBJECT));
    set(scop.get(), "domain", mlvm_k_string("{ S[i] : 0 <= i < 10 }"));
    set(scop.get(), "accesses", mlvm_k_string("{ S[i] -> A[i] }"));
    auto polyhedral = own(mlvm_ilkern_run("ilkern.polyhedral", scop.get(), nullptr));
#ifdef MLVM_HAVE_ISL
    const auto *is_scop = field(field(result_value(polyhedral), "value"), "is_scop");
    check(is_scop->kind == MLVM_K_BOOL && is_scop->as.boolean, "valid ISL domain rejected");
    operation = options("emit_loop_nest");
    polyhedral = own(mlvm_ilkern_run("ilkern.polyhedral", scop.get(), operation.get()));
    check(field(field(result_value(polyhedral), "value"), "ast")->kind == MLVM_K_STRING,
          "polyhedral pipeline did not emit an AST");
#else
    expect_error(polyhedral, "unimplemented-operation");
#endif

    operation = options("not_an_operation");
    expect_error(own(mlvm_ilkern_run(entry->name, nullptr, operation.get())), "unsupported-operation");
    auto schema_payload = own(mlvm_k_new(MLVM_K_OBJECT));
    auto specs = own(mlvm_k_new(MLVM_K_ARRAY));
    auto spec = own(mlvm_k_new(MLVM_K_OBJECT));
    set(spec.get(), "kind", mlvm_k_string("Number"));
    check(mlvm_k_push(specs.get(), spec.release()), "append AST kind");
    set(schema_payload.get(), "specs", specs.release());
    const auto schema_result = own(mlvm_ilkern_run("ilkern.frontend.ast_schema_import",
                                                 schema_payload.get(), nullptr));
    const auto *schema = field(result_value(schema_result), "schema");
    const auto *kinds = field(field(schema, "value"), "kinds");
    check(field(field(kinds, "Number"), "fields")->kind == MLVM_K_ARRAY, "AST kind was not described");

    constexpr char codegen_name[] = "ilkern.lowering.codegen_bridge";
    operation = options("emit_object");
    expect_error(own(mlvm_ilkern_run(codegen_name, nullptr, operation.get())), "invalid-input");
    auto assembly = own(mlvm_k_new(MLVM_K_OBJECT));
    set(assembly.get(), "target", mlvm_k_string("amd64"));
    set(assembly.get(), "assembly", mlvm_k_string(".text\n    ret\n"));
    auto object = own(mlvm_ilkern_run(codegen_name, assembly.get(), operation.get()));
#ifdef MLVM_HAVE_SANDSTONE
    const auto *artifact = field(result_value(object), "object");
    const auto *hex = field(artifact, "hex");
    check(hex->kind == MLVM_K_STRING &&
              std::string_view(hex->as.string).starts_with("7f454c46020101"),
          "ILKERN object emission did not produce ELF64 bytes");
#else
    expect_error(object, "unimplemented-operation");
#endif
    auto machine = own(mlvm_k_new(MLVM_K_OBJECT));
    auto instructions = own(mlvm_k_new(MLVM_K_ARRAY));
    auto mov = own(mlvm_k_new(MLVM_K_OBJECT));
    auto operands = own(mlvm_k_new(MLVM_K_ARRAY));
    check(mlvm_k_push(operands.get(), mlvm_k_string("rax")), "append register");
    check(mlvm_k_push(operands.get(), mlvm_k_integer(42)), "append immediate");
    set(mov.get(), "operands", operands.release());
    set(mov.get(), "opcode", mlvm_k_string("movabs"));
    check(mlvm_k_push(instructions.get(), mov.release()), "append mov");
    check(mlvm_k_push(instructions.get(), mlvm_k_string("ret")), "append ret");
    set(machine.get(), "instructions", instructions.release());
    set(machine.get(), "target", mlvm_k_string("amd64"));
    const auto rendered = own(mlvm_ilkern_run(codegen_name, machine.get(), nullptr));
    check(equals(field(result_value(rendered), "assembly"), "movabs rax, 42\nret"),
          "machine operands were lost in native assembly");
    operation = options("encode_binary");
    const auto encoded = own(mlvm_ilkern_run(codegen_name, machine.get(), operation.get()));
#ifdef MLVM_HAVE_SANDSTONE
    check(equals(field(field(result_value(encoded), "binary"), "hex"), "48b82a00000000000000c3"),
          "native assembly and binary did not encode the same machine instructions");
#else
    expect_error(encoded, "unimplemented-operation");
#endif
    auto raw = own(mlvm_k_new(MLVM_K_OBJECT));
    auto words = own(mlvm_k_new(MLVM_K_ARRAY));
    check(mlvm_k_push(words.get(), mlvm_k_integer(0x12345678)), "append word");
    set(raw.get(), "words", words.release());
    const auto packed = own(mlvm_ilkern_run(codegen_name, raw.get(), operation.get()));
    check(equals(field(field(result_value(packed), "binary"), "hex"), "78563412"), "raw word encoding failed");

    auto route = own(mlvm_k_new(MLVM_K_OBJECT));
    auto route_input = own(mlvm_k_new(MLVM_K_OBJECT));
    set(route.get(), "kernel", mlvm_k_string("bekern.arch.riscv64_encoding"));
    set(route.get(), "operation", mlvm_k_string("encode_rv64i"));
    set(route_input.get(), "instruction", mlvm_k_string("addi a0, a1, -2048"));
    set(route.get(), "payload", route_input.release());
    operation = options("route_arch_operation");
    const auto routed = own(mlvm_ilkern_run("ilkern.backend.arch_bridge", route.get(), operation.get()));
    check(equals(field(field(result_value(routed), "backend_result"), "hex"), "13850580"),
          "architecture bridge did not route to the native encoder");

    constexpr char bekern_name[] = "bekern.isel.instruction_selection";
    const auto *bekern_entry = mlvm_catalog_find(bekern_name);
    check(mlvm_catalog_advertises(bekern_entry, "select_instructions"),
          "BEKERN instruction selection is missing from the MLVM catalog");
    operation = options("select_instructions");
    const auto bekern = own(mlvm_ilkern_run(bekern_name, nullptr, operation.get()));
    check(equals(field(bekern.get(), "kernel"), bekern_name), "wrong BEKERN kernel name");
    check(field(result_value(bekern), "instructions")->kind == MLVM_K_ARRAY,
          "ILKERN did not return BEKERN's instruction list");

    auto backend_stages = own(mlvm_k_new(MLVM_K_ARRAY));
    auto backend_stage = own(mlvm_k_new(MLVM_K_OBJECT));
    set(backend_stage.get(), "module", mlvm_k_string("domainlet.bekern.isel.instruction_selection"));
    set(backend_stage.get(), "operation", mlvm_k_string("select_instructions"));
    check(mlvm_k_push(backend_stages.get(), backend_stage.release()), "append BEKERN stage");
    auto backend_pipeline = own(mlvm_k_new(MLVM_K_OBJECT));
    set(backend_pipeline.get(), "stages", backend_stages.release());
    auto backend_input = own(mlvm_k_new(MLVM_K_OBJECT));
    auto backend_instructions = own(mlvm_k_new(MLVM_K_ARRAY));
    check(mlvm_k_push(backend_instructions.get(), mlvm_k_string("add v0 v1")), "append input instruction");
    set(backend_input.get(), "instructions", backend_instructions.release());
    set(backend_pipeline.get(), "data", backend_input.release());
    const auto backend_composed = own(mlvm_ilkern_run("ilkern.compose.pipeline", backend_pipeline.get(), nullptr));
    const auto *backend_output = field(field(result_value(backend_composed), "data"), "instructions");
    check(backend_output->kind == MLVM_K_ARRAY && backend_output->as.array.len == 1 &&
          equals(backend_output->as.array.items[0], "add v0 v1"),
          "pipeline did not pass its data to the native BEKERN stage");

    operation = options("select_universal");
    auto selection_input = own(mlvm_k_new(MLVM_K_OBJECT));
    auto selection_ops = own(mlvm_k_new(MLVM_K_ARRAY));
    auto selection_op = own(mlvm_k_new(MLVM_K_OBJECT));
    set(selection_op.get(), "id", mlvm_k_string("add"));
    set(selection_op.get(), "opcode", mlvm_k_string("add"));
    check(mlvm_k_push(selection_ops.get(), selection_op.release()), "append source operation");
    set(selection_input.get(), "operations", selection_ops.release());
    auto selection_matches = own(mlvm_k_new(MLVM_K_ARRAY));
    auto selection_match = own(mlvm_k_new(MLVM_K_OBJECT));
    auto covers = own(mlvm_k_new(MLVM_K_ARRAY));
    check(mlvm_k_push(covers.get(), mlvm_k_string("add")), "append covered operation");
    set(selection_match.get(), "covers", covers.release());
    check(mlvm_k_push(selection_matches.get(), selection_match.release()), "append selection match");
    set(selection_input.get(), "matches", selection_matches.release());
    const auto universal = own(mlvm_ilkern_run("ilkern.backend.isel_suite", selection_input.get(), operation.get()));
    check(equals(field(field(result_value(universal), "machine_ir"), "status"), "sat"),
          "ILKERN's universal selector did not run the native solver");

    // A diamond with edge-specific phi uses and an unreachable predecessor.
    auto cfg = own(mlvm_k_new(MLVM_K_OBJECT));
    auto functions = own(mlvm_k_new(MLVM_K_ARRAY));
    auto fn = own(mlvm_k_new(MLVM_K_OBJECT));
    set(fn.get(), "name", mlvm_k_string("f"));
    set(fn.get(), "entry", mlvm_k_string("entry"));
    auto blocks = own(mlvm_k_new(MLVM_K_ARRAY));
    auto add_block = [&](const char *name, std::initializer_list<const char *> successors,
                         mlvm_k_value *instructions) {
        auto block = own(mlvm_k_new(MLVM_K_OBJECT));
        set(block.get(), "name", mlvm_k_string(name));
        set(block.get(), "successors", str_array(successors));
        set(block.get(), "instructions", instructions);
        check(mlvm_k_push(blocks.get(), block.release()), "append block");
    };
    auto empty = [] { return mlvm_k_new(MLVM_K_ARRAY); };
    add_block("entry", {"left", "right"}, empty());
    add_block("left", {"join"}, empty());
    add_block("right", {"join"}, empty());
    add_block("dead", {"join"}, empty());
    auto phi_instructions = own(empty());
    auto phi = own(mlvm_k_new(MLVM_K_OBJECT));
    set(phi.get(), "op", mlvm_k_string("phi"));
    set(phi.get(), "result", mlvm_k_string("z"));
    auto incoming = own(empty());
    for (auto pair : {std::pair{"left", "x"}, std::pair{"right", "y"},
                      std::pair{"dead", "q"}}) {
        auto edge = own(mlvm_k_new(MLVM_K_OBJECT));
        set(edge.get(), "block", mlvm_k_string(pair.first));
        set(edge.get(), "value", mlvm_k_string(pair.second));
        check(mlvm_k_push(incoming.get(), edge.release()), "append incoming");
    }
    set(phi.get(), "incoming", incoming.release());
    check(mlvm_k_push(phi_instructions.get(), phi.release()), "append phi");
    add_block("join", {}, phi_instructions.release());
    set(fn.get(), "blocks", blocks.release());
    check(mlvm_k_push(functions.get(), fn.release()), "append function");
    set(cfg.get(), "functions", functions.release());
    operation = options("solve_liveness");
    auto live = own(mlvm_ilkern_run("ilkern.analysis.dataflow_facts", cfg.get(), operation.get()));
    auto facts = field(field(result_value(live), "liveness"), "f");
    check(contains(field(field(facts, "left"), "live_out"), "x") &&
          !contains(field(field(facts, "left"), "live_out"), "y") &&
          contains(field(field(facts, "right"), "live_out"), "y") &&
          !contains(field(field(facts, "join"), "live_in"), "x"),
          "phi operands must be live on their incoming edges only");
    operation = options("compute_frontiers");
    auto frontier = own(mlvm_ilkern_run("ilkern.graphs.dominance", cfg.get(), operation.get()));
    const auto *frontiers = field(field(result_value(frontier), "frontiers"), "f");
    check(contains(field(frontiers, "left"), "join") &&
          !mlvm_k_get(frontiers, "dead"), "unreachable predecessors polluted dominance frontier");
    operation = options("check_dominance");
    set(cfg.get(), "a", mlvm_k_string("missing"));
    set(cfg.get(), "b", mlvm_k_string("missing"));
    auto query = own(mlvm_ilkern_run("ilkern.graphs.dominance", cfg.get(), operation.get()));
    check(!field(field(result_value(query), "dominates"), "f")->as.boolean,
          "unknown blocks must not dominate themselves");

    auto mutable_fn = const_cast<mlvm_k_value *>(field(cfg.get(), "functions")->as.array.items[0]);
    auto join = const_cast<mlvm_k_value *>(field(mutable_fn, "blocks")->as.array.items[4]);
    auto reordered = own(empty());
    auto nop = own(mlvm_k_new(MLVM_K_OBJECT));
    set(nop.get(), "op", mlvm_k_string("nop"));
    check(mlvm_k_push(reordered.get(), nop.release()), "append nop");
    check(mlvm_k_push(reordered.get(), mlvm_k_clone(field(join, "instructions")->as.array.items[0])),
          "append reordered phi");
    set(join, "instructions", reordered.release());
    operation = options("check_phi_consistency");
    auto verified = own(mlvm_ilkern_run("ilkern.verify.ir_verifier", cfg.get(), operation.get()));
    check(!field(result_value(verified), "valid")->as.boolean &&
          equals(field(field(result_value(verified), "diagnostics")->as.array.items[0], "code"),
                 "phi-not-at-start"), "phi ordering was not verified");

    auto loop_cfg = own(mlvm_k_new(MLVM_K_OBJECT));
    auto loop_functions = own(mlvm_k_new(MLVM_K_ARRAY));
    auto loop_fn = own(mlvm_k_new(MLVM_K_OBJECT));
    set(loop_fn.get(), "name", mlvm_k_string("loop"));
    auto loop_blocks = own(mlvm_k_new(MLVM_K_ARRAY));
    auto loop_block = [&](const char *name, std::initializer_list<const char *> successors) {
        auto block = own(mlvm_k_new(MLVM_K_OBJECT));
        set(block.get(), "name", mlvm_k_string(name));
        set(block.get(), "successors", str_array(successors));
        check(mlvm_k_push(loop_blocks.get(), block.release()), "append loop block");
    };
    loop_block("entry", {"header"});
    loop_block("header", {"latch1", "latch2"});
    loop_block("latch1", {"header"});
    loop_block("latch2", {"header"});
    set(loop_fn.get(), "blocks", loop_blocks.release());
    check(mlvm_k_push(loop_functions.get(), loop_fn.release()), "append loop function");
    set(loop_cfg.get(), "functions", loop_functions.release());
    operation = options("compute_loop_depth");
    auto depths = own(mlvm_ilkern_run("ilkern.graphs.loop_nest", loop_cfg.get(), operation.get()));
    check(field(field(field(result_value(depths), "loop_depth"), "loop"), "header")->as.integer == 1,
          "multiple latches must not count as nested loops");

    check(!mlvm_ilkern_run("missing.kernel", nullptr, nullptr), "unknown name should return NULL");
}
