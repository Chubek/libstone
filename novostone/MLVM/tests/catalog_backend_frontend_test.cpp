#include "MLVM/backend/native.h"
#include "MLVM/ir/compiler.h"
#include "../ir/compiler_detail.hpp"
#include "../ir/scalar.hpp"

#include <iostream>

namespace {

using namespace mlvm::ilkern::detail;
using Text = std::string_view;
using Node = const mlvm_k_value *;

void check(bool condition, Text message)
{
    if (!condition)
        throw std::runtime_error(std::string(message));
}

template<typename... Values>
Value list(Values... values)
{
    auto result = array();
    (push(result.get(), std::move(values)), ...);
    return result;
}

void fields(mlvm_k_value *) {}

template<typename... Fields>
void fields(mlvm_k_value *result, Text name, Value value, Fields... rest)
{
    put(result, name, std::move(value));
    fields(result, std::move(rest)...);
}

template<typename... Fields>
Value record(Fields... input)
{
    auto result = object();
    fields(result.get(), std::move(input)...);
    return result;
}

Value run(const char *kernel, Text op, Value payload = object(), Text error = {})
{
    const auto options = record("operation", string(op));
    const auto result = owned(mlvm_ilkern_run(kernel, payload.get(), options.get()));
    const auto envelope = get(result.get(), "result");
    const auto status = text(get(envelope, "status"));
    if (error.empty() ? status != "ok" : status != "error") {
        std::string message = std::string(kernel) + "." + std::string(op) + ": unexpected status";
        for (auto item : items(get(envelope, "diagnostics")))
            message += ": " + std::string(text(get(item, "message")));
        throw std::runtime_error(message);
    }
    if (!error.empty()) {
        const auto diagnostics = items(get(envelope, "diagnostics"));
        check(!diagnostics.empty() && text(get(diagnostics.front(), "code")) == error, "incorrect diagnostic");
    }
    return clone(get(envelope, "value"));
}

void architecture()
{
    // Independent assembler goldens: LLVM MC (except TriCore, whose
    // bit fields are cross-checked against the Ghidra and QEMU tables).
    constexpr struct {
        const char *kernel;
        Text op, instruction, hex;
    } cases[]{
        {"bekern.arch.amd64_avx", "lower_vzeroupper", "vzeroupper", "c5f877"},
        {"bekern.arch.amd64_vzeroupper", "lower_vzeroupper", "vzeroupper", "c5f877"},
        {"bekern.arch.amd64_bitmanip", "lower_bmi", "andn r9, r10, r11", "c442a8f2cb"},
        {"bekern.arch.amd64_bitmanip", "lower_bmi2", "pext r9, r10, r11", "c442aaf5cb"},
        {"bekern.arch.amd64_bitmanip", "lower_adx", "adcx r9, r10", "664d0f38f6ca"},
        {"bekern.arch.amd64_fma", "fuse_multiply_add", "vfmadd231ss xmm9, xmm10, xmm11", "c44229b9cb"},
        {"bekern.arch.amd64_fp", "lower_x87", "fadd st0, st3", "d8c3"},
        {"bekern.arch.amd64_fp", "lower_sse_fp", "addsd xmm9, xmm10", "f2450f58ca"},
        {"bekern.arch.amd64_fp", "lower_fp16", "vcvtph2ps ymm9, xmm10", "c4427d13ca"},
        {"bekern.arch.amd64_fp", "lower_bfloat16", "vcvtneps2bf16 xmm9, xmm10", "62527e0872ca"},
        {"bekern.arch.amd64_sse4", "lower_popcnt", "popcnt r9, r10", "f34d0fb8ca"},
        {"bekern.arch.x86_sse4", "lower_popcnt", "popcnt eax, edx", "f30fb8c2"},
        {"bekern.arch.arm32_neon", "lower_vfp", "vsub.f64 d3, d17, d20", "e43b31ee"},
        {"bekern.arch.avr_xmega", "lower_rmw", "xch Z, r17", "1493"},
        {"bekern.arch.avr_xmega", "lower_xmega", "eijmp", "1994"},
        {"bekern.arch.ppc64_vsx", "lower_vsx_loads", "lxvd2x vs35, r3, r7", "7c633e99"},
        {"bekern.arch.riscv32_zc", "lower_zc", "c.mul a0, a1", "4d9d"},
        {"bekern.arch.riscv64_zba", "lower_zba", "sh2add.uw a0, a1, a2", "3bc5c520"},
        {"bekern.arch.riscv64_zba", "lower_address_generation", "sh3add a0, a1, a2", "33e5c520"},
        {"bekern.arch.riscv64_zbb", "lower_zbb", "maxu a0, a1, a2", "33f5c50a"},
        {"bekern.arch.riscv64_zbb", "lower_zbc", "clmulh a0, a1, a2", "33b5c50a"},
        {"bekern.arch.riscv64_zbb", "lower_zbs", "bset a0, a1, a2", "3395c528"},
        {"bekern.arch.riscv64_zbb", "lower_clz_ctz", "ctzw a0, a1", "1b951560"},
        {"bekern.arch.tricore_v2", "lower_saturation", "adds d7, d3, d4", "0b432070"},
        {"bekern.arch.tricore_v2", "lower_v2", "adds.u d7, d3, d4", "0b433070"},
        {"bekern.arch.tricore_v2", "lower_circular_addressing", "ld.w d1, [a2+c]-4", "29213cf5"},
    };
    for (const auto &row : cases) {
        const auto value = run(row.kernel, row.op, record("instruction", string(row.instruction)));
        check(text(get(value.get(), "hex")) == row.hex, row.instruction);
    }
    run("bekern.arch.amd64_avx", "lower_vzeroupper", record("features", array()), "invalid-input");
    run("bekern.arch.x86_sse4", "lower_popcnt", record("instruction", string("popcnt r9, r10")), "invalid-input");
    run("bekern.arch.amd64_fma", "fuse_multiply_add",
        record("instruction", string("fmul_add xmm1, xmm2, xmm3"), "type", string("f64")), "invalid-input");
    run("bekern.arch.riscv32_zc", "lower_zc",
        record("instruction", string("c.not x16")), "invalid-input");
    auto btf = run("bekern.arch.bpf_btf", "lower_btf",
                   record("btf_types", list(record("kind", string("int"), "name", string("i32"),
                                                   "size", integer(4), "signed", boolean(true)),
                                            record("kind", string("ptr"), "type", integer(1)))));
    const auto sections = items(get(btf.get(), "sections"));
    check(sections.size() == 1 && text(get(sections[0], "hex")) ==
        "9feb010018000000000000001c0000001c00000005000000010000000000000104000000200000010000000000000002010000000069333200",
        "BTF header, records, or string table encoded incorrectly");
}

void frontends()
{
    const auto lex = run("ilkern.frontend.lexical_import", "tokenize_source",
                         record("source", string("let x = 0x2a; /* tail */\nreturn \"hi\\n\";")));
    const auto tokens = items(get(get(lex.get(), "lexical_stream"), "tokens"));
    check(tokens.size() == 9 && text(get(tokens[0], "kind")) == "KEYWORD" &&
          get(tokens[3], "value")->as.integer == 42 && text(get(tokens[6], "value")) == "hi\n",
          "lexical spans or cooked values were lost");
    const auto broken = run("ilkern.frontend.lexical_import", "tokenize_source",
                            record("source", string("\"unterminated")));
    check(items(get(get(broken.get(), "lexical_stream"), "diagnostics")).size() == 1,
          "lexer did not diagnose an unterminated string");

    const auto specs = list(record("kind", string("Literal"),
                                   "fields", list(record("name", string("value"), "default", integer(4)))),
                            record("kind", string("List"),
                                   "fields", list(record("name", string("children"),
                                                         "child", boolean(true), "many", boolean(true)))));
    const auto node = run("ilkern.frontend.ast_schema_import", "build_ast_node",
                          record("specs", clone(specs.get()), "kind", string("Literal")));
    check(get(get(get(node.get(), "ast"), "value"), "value")->as.integer == 4, "schema default was not applied");
    const auto invalid = run("ilkern.frontend.ast_schema_import", "validate_ast_for_il",
                             record("specs", clone(specs.get()), "ast",
                                    record("kind", string("List"), "children", list(integer(1)))));
    const auto issues = items(get(get(get(invalid.get(), "validation"), "value"), "diagnostics"));
    check(issues.size() == 1 && items(get(issues[0], "path")).size() == 2,
          "AST validator must identify the invalid child");
    check(!get(get(get(invalid.get(), "il_seed"), "metadata"), "frontend_schema_validated")->as.boolean,
          "invalid AST must not mark the IL seed validated");
    const auto syntax = run("ilkern.frontend.validation_import", "validate_syntax",
                            record("ast", record("kind", string("Break"))));
    check(!get(syntax.get(), "valid")->as.boolean, "break outside a loop was accepted");

    const auto mod = record("name", string("demo"),
                            "functions", list(record("name", string("answer"), "results", list(string("i64")),
                                "blocks", list(record("name", string("entry"),
                                    "instructions", list(record("op", string("const"), "type", string("i64"),
                                                               "result", string("%v"), "value", integer(42))),
                                    "terminator", record("op", string("ret"), "value", string("%v")))))));
    auto emitted = run("ilkern.frontend.directive_emit", "emit_source", clone(mod.get()));
    check(text(get(emitted.get(), "source")) ==
        ".module demo\n\n.func answer() -> i64\n.bb entry:\n    %v = const 42 : i64\n    ret %v\n.endfunc\n",
        "DOMIL module emission failed");
    auto rules = list(record("name", string("to_mid"), "source", record("op", string("const")),
                             "target", record("op", string("mid"))),
                      record("name", string("to_final"), "source", record("op", string("mid")),
                             "target", record("op", string("final"))));
    auto rewrites = run("ilkern.dialects.dialect_pattern_rewriter", "saturate_rewrites",
                        record("module", clone(mod.get()), "rules", std::move(rules)));
    check(get(rewrites.get(), "reached_fixpoint")->as.boolean &&
          items(get(rewrites.get(), "applications")).size() == 2,
          "rewrite did not reach the fixpoint in ordered passes");
}

void langsys()
{
    auto pool = run("langsys.generator.constant_pool", "emit_data_section",
                    record("constants", list(string("hi"), integer(42), string("hi"))));
    check(get(pool.get(), "size")->as.integer == 16 &&
          items(get(pool.get(), "constant_pool")).size() == 2,
          "constant section failed to deduplicate and align");
    auto ranges = run("langsys.generator.exception_table", "emit_lsda",
                      record("ranges", list(record("start", integer(4), "end", integer(9),
                                                   "landing_pad", integer(20)))));
    const auto bytes = items(get(ranges.get(), "bytes"));
    check(bytes.size() == 8 && bytes[4]->as.integer == 4 && bytes[6]->as.integer == 20,
          "cleanup LSDA did not encode its call-site interval");
    auto line = run("langsys.generator.debug_info", "emit_dwarf_line",
                    record("source_map", list(record("address", integer(0x10), "file", string("source.c"),
                                                     "line", integer(3), "column", integer(2))),
                           "end_address", integer(0x14)));
    check(text(get(line.get(), "section")) == ".debug_line" && get(line.get(), "row_count")->as.integer == 1,
          "DWARF line section failed to describe the source row");
    auto thunk = run("langsys.generator.trampoline", "emit_interface_adapter",
                     record("abi", string("amd64-sysv"), "this_adjustment", integer(-8),
                            "slot", integer(0), "itable", list(string("implementation"))));
    const auto fixups = items(get(thunk.get(), "relocations"));
    check(text(get(thunk.get(), "hex")) == "49bbf8ffffffffffffff4c01dfe900000000" &&
          fixups.size() == 1 && get(fixups[0], "offset")->as.integer == 14 &&
          text(get(fixups[0], "symbol")) == "implementation",
          "interface adapter did not emit receiver adjustment and a relocatable tail jump");
    const auto live = list(record("name", string("value"), "kind", string("stack"), "dwarf_register", integer(7),
                                  "offset", integer(8), "size", integer(8), "reference", boolean(true)));
    const auto gc = run("langsys.generator.gc_metadata", "emit_stack_map",
                        record("functions", list(record("address", integer(0x10), "stack_size", integer(16),
                            "safepoints", list(record("id", integer(1), "offset", integer(4),
                                                      "live", clone(live.get())))))));
    check(text(get(gc.get(), "section")) == ".llvm_stackmaps" && get(gc.get(), "size")->as.integer == 80,
          "LLVM stack-map section had the wrong record size or alignment");
    const auto bitmap = run("langsys.generator.gc_metadata", "emit_reftype_map",
                            record("live", clone(live.get())));
    check(items(get(bitmap.get(), "bits"))[0]->as.integer == 1, "GC bitmap omitted a live reference");
    const auto poll = run("langsys.generator.gc_metadata", "emit_safepoint_poll",
                          record("abi", string("amd64-sysv"), "call_safe", boolean(true),
                                 "poll_symbol", string("gc_poll")));
    check(text(get(poll.get(), "hex")) == "e800000000" &&
          get(poll.get(), "resume_offset")->as.integer == 5,
          "safepoint poll does not map to the native call return address");
    auto handshake = run("langsys.interop.version_handshake", "negotiate_version",
                         record("local_manifest", record("versions", list(integer(1), integer(3)),
                                                         "features", list(string("new"))),
                                "peer_manifest", record("versions", list(integer(3), integer(1)),
                                                        "requires", list(string("new")))));
    check(get(handshake.get(), "version")->as.integer == 3 &&
          get(handshake.get(), "compatible")->as.boolean,
          "handshake failed to choose the highest compatible version");
    auto transfer = run("langsys.interop.ownership_bridge", "transfer",
                        record("actor", string("source"), "target_owner", string("target"),
                               "handle", record("id", string("obj"), "owner", string("source"),
                                                "refcount", integer(1), "generation", integer(2))));
    check(get(get(transfer.get(), "handle"), "generation")->as.integer == 3, "transfer did not invalidate old leases");
    const auto type = record("name", string("Point"), "fields",
                             list(record("name", string("valid"), "type", string("bool")),
                                  record("name", string("x"), "type", string("i32"))));
    const auto boxed = run("langsys.interop.object_protocol", "box_object",
                            record("object_type", clone(type.get()), "endianness", string("big"),
                                   "fields", record("valid", boolean(true), "x", integer(-42))));
    check(get(boxed.get(), "size")->as.integer == 8, "object layout did not pad the aligned field");
    const auto object = run("langsys.interop.object_protocol", "unbox_object",
                            record("object_type", clone(type.get()), "endianness", string("big"),
                                   "bytes", clone(get(boxed.get(), "bytes"))));
    check(get(get(object.get(), "fields"), "x")->as.integer == -42, "boxed field failed signed byte roundtrip");
    const auto schema = record("id", string("example"), "version", integer(2), "type", string("object"),
                               "fields", record("enabled", string("bool")));
    const auto wire = run("langsys.interop.serialization_bridge", "encode_value",
                          record("schema", clone(schema.get()), "value", record("enabled", boolean(true))));
    const auto decoded = run("langsys.interop.serialization_bridge", "decode_value",
                             record("schema", clone(schema.get()), "wire", clone(get(wire.get(), "wire"))));
    check(get(get(decoded.get(), "value"), "enabled")->as.boolean, "serialized value failed schema roundtrip");
    run("langsys.interop.serialization_bridge", "decode_value",
        record("schema", clone(schema.get()), "wire",
               string(R"({"id":"example","version":2,"version":3,"value":{"enabled":true}})")), "invalid-input");
    const auto call = run("langsys.interop.ipc_bridge", "encode_request",
                          record("call", record("method", string("tick"), "id", integer(5),
                                                "params", list(integer(1)))));
    const auto route = run("langsys.interop.ipc_bridge", "route_call",
                           record("wire", clone(get(call.get(), "wire")),
                                  "routes", record("tick", record("endpoint", string("ipc:///test")))));
    check(text(get(route.get(), "endpoint")) == "ipc:///test" && get(get(route.get(), "call"), "id")->as.integer == 5,
          "JSON-RPC bridge lost request correlation or endpoint selection");
    auto reductions = run("ilkern.intrinsics", "lower_reductions",
                          record("element_type", string("i64"), "operator", string("add"),
                                 "lanes", list(integer(1), integer(2), integer(3), integer(4)),
                                 "allow_reassociate", boolean(true)));
    const auto lowered = get(get(reductions.get(), "value"), "module");
    check(mlvm::ir::scalar::from_module(lowered).code().size() == 8,
          "forwarded reduction did not produce executable scalar IR");
    auto shuffle = run("langsys.intrinsics.shuffle_canonicalization", "fold_lane_permutations",
                       record("input_width", integer(4), "indices", list(integer(2), integer(3), integer(1)),
                              "outer_indices", list(integer(1), integer(0)),
                              "lanes", list(integer(10), integer(20), integer(30), integer(40))));
    check(items(get(shuffle.get(), "lanes"))[0]->as.integer == 40, "shuffle composition selected the wrong lane");
}

} // namespace

int main()
{
    try {
        architecture();
        frontends();
        langsys();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
