#include "lshiba30.hpp"
#include "internal.hpp"
#include "lua_library.hpp"
#include "shiba30_lua.h"
#include "shiba30_semantic.h"
#include "shiba30_diag.h"
#include <ccamr/vm.hpp>
#include <cstring>
#include <iterator>
#include <limits>
#include <type_traits>

namespace {
using namespace ccamr;
using Args = std::span<const Value>;
constexpr auto contextKey = "shiba30.binding.context";
constexpr auto phaseKey = "shiba30.binding.phase";
constexpr const char *phaseNames[] = {"analyze", "transform", "adapt", "desugar"};

const sh_context *context(State &state) {
    return reinterpret_cast<const sh_context *>(
        *state.find_value(contextKey)->as_light_userdata());
}

void arity(Args args, size_t count, Span where, const char *signature) {
    if (args.size() != count) throw Error(where, string("expected lshiba30.") + signature);
}

sh_id idOf(const Value &value) {
    std::int64_t id;
    if (value.is_number() && tointeger(value, id) && id >= 0 && id < SH_NONE)
        return static_cast<sh_id>(id);
    return SH_NONE;
}

Value idValue(sh_id id) {
    return id == SH_NONE ? Value{} : Value(std::int64_t(id));
}

const string &cstring(const Value &value, Span where, const char *name) {
    const auto *text = value.as_string();
    if (!text || text->find('\0') != string::npos)
        throw Error(where, string(name) + " must be a string without NUL bytes");
    return *text;
}

Value root(State &state, Args args, Span where) {
    arity(args, 0, where, "root()");
    return idValue(sh_root(context(state), SH_AST));
}

Value count(State &state, Args args, Span where) {
    arity(args, 0, where, "count()");
    return Value(std::int64_t(sh_count(context(state), SH_AST)));
}

Value atxCount(State &state, Args args, Span where) {
    arity(args, 0, where, "atx_count()");
    return Value(std::int64_t(sh_atx_count(context(state))));
}

Value atx(State &state, Args args, Span where) {
    arity(args, 1, where, "atx(index)");
    sh_atx_spec spec{};
    if (!sh_atx_at(context(state), idOf(args[0]), &spec)) return {};
    auto &heap = *state.gc_heap();
    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    result.raw_set(Value("slot"), Value(atx_slot_name(spec.slot)), where);
    result.raw_set(Value("label"), Value(spec.label), where);
    result.raw_set(Value("ebnf"), Value(spec.ebnf), where);
    result.raw_set(Value("keyword"), Value(spec.keyword ? spec.keyword : ""), where);
    result.raw_set(Value("priority"), Value(std::int64_t(spec.priority)), where);
    result.raw_set(Value("max_tokens"), Value(std::int64_t(spec.max_tokens)), where);
    return fields.value();
}

Value node(State &state, Args args, Span where) {
    arity(args, 1, where, "node(id)");
    sh_node node;
    if (!sh_get(context(state), SH_AST, idOf(args[0]), &node)) return {};

    auto &heap = *state.gc_heap();
    GcRoot children(heap, heap.make_table());
    auto &array = *table_of(children.value());
    for (size_t i = 0; i < node.count; ++i)
        array.raw_set_int(std::int64_t(i + 1), idValue(node.children[i]), where);

    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    result.raw_set(Value("kind"), Value(node.kind), where);
    result.raw_set(Value("text"), Value(node.text), where);
    result.raw_set(Value("begin"), Value(std::int64_t(node.begin)), where);
    result.raw_set(Value("end"), Value(std::int64_t(node.end)), where);
    result.raw_set(Value("children"), children.value(), where);
    return fields.value();
}

Value semanticStatus(State &state, Args args, Span where) {
    arity(args, 0, where, "semantic_status()");
    return Value(std::int64_t(sh_semantic_status(context(state))));
}

Value semanticDeclaration(State &state, Args args, Span where) {
    arity(args, 1, where, "semantic_declaration(id)");
    auto id = idOf(args[0]);
    return id == SH_NONE ? Value{} : idValue(sh_semantic_declaration(context(state), id));
}

// Copy borrowed SDK strings into VM objects before returning to scripts.
Value sizeValue(std::uint64_t n) {
    return n <= std::uint64_t(std::numeric_limits<std::int64_t>::max())
        ? Value(std::int64_t(n)) : Value(std::to_string(n));
}
Value textValue(const char *text) { return text ? Value(text) : Value{}; }

Value semanticRevision(State &state, Args args, Span where) {
    arity(args, 0, where, "semantic_revision()");
    return sizeValue(sh_semantic_revision(context(state)));
}

Value semanticType(State &state, Args args, Span where) {
    arity(args, 1, where, "semantic_type(id)");
    sh_semantic_type type{};
    if (!sh_semantic_type_at(context(state), idOf(args[0]), &type)) return {};
    auto &heap = *state.gc_heap();
    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    result.raw_set(Value("spelling"), textValue(type.spelling), where);
    result.raw_set(Value("pointers"), Value(std::int64_t(type.pointers)), where);
    result.raw_set(Value("is_unsigned"), Value(type.is_unsigned != 0), where);
    result.raw_set(Value("read_only"), Value(type.read_only != 0), where);
    result.raw_set(Value("has_extent"), Value(type.has_extent != 0), where);
    if (type.has_extent) result.raw_set(Value("extent"), sizeValue(type.extent), where);
    return fields.value();
}

Value semanticVisible(State &state, Args args, Span where) {
    arity(args, 1, where, "semantic_visible(id)");
    auto id = idOf(args[0]);
    auto &heap = *state.gc_heap();
    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    size_t count = sh_semantic_visible_count(context(state), id);
    for (size_t i = 0; i < count; ++i)
        result.raw_set_int(std::int64_t(i + 1), textValue(sh_semantic_visible_at(context(state), id, i)), where);
    return fields.value();
}

Value diagnosticCount(State &state, Args args, Span where) {
    arity(args, 0, where, "diag_count()");
    return sizeValue(sh_diag_count(context(state)));
}

Value diagnostic(State &state, Args args, Span where) {
    arity(args, 1, where, "diag(index)");
    std::int64_t index;
    if (!args[0].is_number() || !tointeger(args[0], index) || index < 0 ||
        std::uint64_t(index) > std::numeric_limits<size_t>::max()) return {};
    sh_diag_record diag{};
    if (!sh_diag_at(context(state), static_cast<size_t>(index), &diag)) return {};
    auto &heap = *state.gc_heap();
    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    result.raw_set(Value("code"), textValue(diag.code), where);
    result.raw_set(Value("message"), textValue(diag.message), where);
    result.raw_set(Value("severity"), Value(std::int64_t(diag.severity)), where);
    result.raw_set(Value("has_span"), Value(diag.has_span != 0), where);
    result.raw_set(Value("file"), textValue(diag.file), where);
    result.raw_set(Value("begin"), sizeValue(diag.begin), where);
    result.raw_set(Value("end"), sizeValue(diag.end), where);
    result.raw_set(Value("line"), sizeValue(diag.line), where);
    result.raw_set(Value("byte_column"), sizeValue(diag.byte_column), where);
    result.raw_set(Value("logical_file"), textValue(diag.logical_file), where);
    result.raw_set(Value("logical_line"), sizeValue(diag.logical_line), where);
    return fields.value();
}

Value instructionCount(State &state, Args args, Span where) {
    arity(args, 0, where, "instruction_count()");
    return Value(std::int64_t(sh_instruction_count(context(state))));
}

Value instruction(State &state, Args args, Span where) {
    arity(args, 1, where, "instruction(id)");
    sh_instruction instruction;
    if (!sh_instruction_at(context(state), idOf(args[0]), &instruction)) return {};

    auto &heap = *state.gc_heap();
    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    result.raw_set(Value("op"), Value(instruction.op), where);
    result.raw_set(Value("text"), Value(instruction.text), where);
    result.raw_set(Value("origin"), idValue(instruction.origin), where);
    return fields.value();
}

Value edgeCount(State &state, Args args, Span where) {
    arity(args, 0, where, "edge_count()");
    return Value(std::int64_t(sh_edge_count(context(state))));
}

Value edge(State &state, Args args, Span where) {
    arity(args, 1, where, "edge(index)");
    sh_edge edge;
    sh_id index = idOf(args[0]);
    if (index == SH_NONE || !sh_edge_at(context(state), index, &edge)) return {};

    auto &heap = *state.gc_heap();
    GcRoot fields(heap, heap.make_table());
    auto &result = *table_of(fields.value());
    result.raw_set(Value("from"), idValue(edge.from), where);
    result.raw_set(Value("to"), idValue(edge.to), where);
    result.raw_set(Value("relation"), Value(edge.relation), where);
    return fields.value();
}

sh_context &mutableContext(State &state, sh_phase phase, Span where, const char *name) {
    if (*state.find_value(phaseKey)->as_integer() != phase)
        throw Error(where, string("lshiba30.") + name + " is only available in " + phaseNames[phase] +
                               " passes");
    return *const_cast<sh_context *>(context(state));
}

void checkMutation(sh_context &ctx, bool ok, Span where) {
    if (!ok) {
        // A Lua protected call may recover from this operation's diagnostic.
        auto message = std::exchange(ctx.error, {});
        throw Error(where, message.empty() ? "Shiba30 mutation failed" : std::move(message));
    }
}

Value semanticEmit(State &state, Args args, Span where) {
    auto &ctx = mutableContext(state, SH_ANALYZE, where, "semantic_emit");
    arity(args, 4, where, "semantic_emit(id, code, message, warning)");
    auto id = idOf(args[0]);
    if (id == SH_NONE) throw Error(where, "semantic diagnostic requires an AST node ID");
    auto &code = cstring(args[1], where, "code");
    auto &message = cstring(args[2], where, "message");
    if (!args[3].is_boolean()) throw Error(where, "warning must be a Boolean");
    checkMutation(ctx, sh_semantic_emit(&ctx, id, code.c_str(), message.c_str(),
                                      args[3].truthy()), where);
    return {};
}

Value rewrite(State &state, Args args, Span where) {
    auto phase = *state.find_value(phaseKey)->as_integer();
    auto &ctx = mutableContext(state, phase == SH_DESUGAR ? SH_DESUGAR : SH_TRANSFORM, where, "rewrite");
    arity(args, 3, where, "rewrite(id, kind, text)");
    auto &kind = cstring(args[1], where, "kind");
    auto &text = cstring(args[2], where, "text");
    checkMutation(ctx, sh_rewrite(&ctx, idOf(args[0]), kind.c_str(), text.c_str()), where);
    return {};
}

// Preserve source spans while replacing an extension node's children.
Value replace(State &state, Args args, Span where) {
    auto phase = *state.find_value(phaseKey)->as_integer();
    auto &ctx = mutableContext(state, phase == SH_DESUGAR ? SH_DESUGAR : SH_TRANSFORM, where, "replace");
    if (args.size() < 3) throw Error(where, "expected lshiba30.replace(id, kind, text, ...children)");
    sh_node n{};
    auto id = idOf(args[0]);
    if (!sh_get(&ctx, SH_AST, id, &n)) throw Error(where, "invalid node ID");
    auto &kind = cstring(args[1], where, "kind");
    auto &text = cstring(args[2], where, "text");
    Ids children;
    for (size_t i = 3; i < args.size(); ++i) children.push_back(idOf(args[i]));
    n.kind = kind.c_str();
    n.text = text.c_str();
    n.children = children.data();
    n.count = children.size();
    checkMutation(ctx, sh_replace(&ctx, id, &n), where);
    return {};
}

Value clearIR(State &state, Args args, Span where) {
    auto &ctx = mutableContext(state, SH_ADAPT, where, "clear_ir");
    arity(args, 0, where, "clear_ir()");
    checkMutation(ctx, sh_clear_ir(&ctx), where);
    return {};
}

Value emit(State &state, Args args, Span where) {
    auto &ctx = mutableContext(state, SH_ADAPT, where, "emit");
    arity(args, 3, where, "emit(op, text, origin)");
    auto origin = idOf(args[2]);
    if (origin == SH_NONE && !args[2].is_nil())
        throw Error(where, "origin must be an AST node ID or nil");
    sh_instruction instruction{cstring(args[0], where, "op").c_str(),
                               cstring(args[1], where, "text").c_str(), origin};
    sh_id id = sh_emit(&ctx, &instruction);
    checkMutation(ctx, id != SH_NONE, where);
    return idValue(id);
}

Value connect(State &state, Args args, Span where) {
    auto &ctx = mutableContext(state, SH_ADAPT, where, "connect");
    arity(args, 3, where, "connect(from, to, relation)");
    sh_edge edge{idOf(args[0]), idOf(args[1]), cstring(args[2], where, "relation").c_str()};
    checkMutation(ctx, sh_connect(&ctx, &edge), where);
    return {};
}

void bindNative(State &state, const char *name, NativeFn fn) {
    require(state.register_function(string("__shiba30_bindings.") + name, fn),
            "could not initialize lshiba30 bindings");
}

template <sh_phase Phase> int runStage(sh_context *ctx, void *user) {
    return ctx->protect([&] {
        require(!ctx->no_scripts, "script extensions disabled");
        const auto &source = *static_cast<const string *>(user);
        const string label = string("Lua ") + phaseNames[Phase] + " stage";
        try {
            shiba_lua::Libraries libraries(ctx);
            State state;
            shiba_lua::bind_readonly(state, ctx);
            libraries.bind(state, "__shiba30_bindings");
            require(state.register_value(phaseKey, Value(std::int64_t(Phase))),
                    "could not initialize lshiba30 phase");
            bindNative(state, "rewrite", &rewrite);
            bindNative(state, "semantic_emit", &semanticEmit);
            bindNative(state, "replace", &replace);
            bindNative(state, "clear_ir", &clearIR);
            bindNative(state, "emit", &emit);
            bindNative(state, "connect", &connect);
            auto chunk = parse(source, state.limits());
            // Inject a lexical alias without shifting user source positions.
            auto prelude = parse("local lshiba30=__shiba30_bindings; __shiba30_bindings=nil");
            auto &statements = prelude.body.statements;
            chunk.body.statements.insert(chunk.body.statements.begin(),
                                         std::make_move_iterator(statements.begin()),
                                         std::make_move_iterator(statements.end()));
            auto program = compile(chunk, state.limits());
            program.source_name = "=" + label;
            VM(state.limits()).execute(state, program);
        } catch (const Error &error) {
            if (!error.trace().empty()) throw std::runtime_error(error.lua_message());
            throw std::runtime_error(label + ":" + std::to_string(error.reported_line()) + ":" +
                                     std::to_string(error.where().begin.column) + ": " +
                                     error.what());
        }
    });
}
} // namespace

void shiba_lua::bind_readonly(State &state, const sh_context *ctx) {
    require(state.register_value(contextKey, Value(LightUserdata{
                                                  reinterpret_cast<std::uintptr_t>(ctx)})),
            "could not initialize lshiba30 context");
    bindNative(state, "root", &root);
    bindNative(state, "semantic_status", &semanticStatus);
    bindNative(state, "semantic_revision", &semanticRevision);
    bindNative(state, "semantic_type", &semanticType);
    bindNative(state, "semantic_visible", &semanticVisible);
    bindNative(state, "diag_count", &diagnosticCount);
    bindNative(state, "diag", &diagnostic);
    bindNative(state, "semantic_declaration", &semanticDeclaration);
    bindNative(state, "count", &count);
    bindNative(state, "node", &node);
    bindNative(state, "atx_count", &atxCount);
    bindNative(state, "atx", &atx);
    bindNative(state, "instruction_count", &instructionCount);
    bindNative(state, "instruction", &instruction);
    bindNative(state, "edge_count", &edgeCount);
    bindNative(state, "edge", &edge);
}

int sh_lua_stage(sh_context *ctx, sh_phase phase, const char *script) {
    if (!ctx) return 0;
    // C callers can pass an invalid enum representation.
    std::underlying_type_t<sh_phase> rawPhase;
    std::memcpy(&rawPhase, &phase, sizeof rawPhase);
    constexpr sh_pass callbacks[] = {&runStage<SH_ANALYZE>, &runStage<SH_TRANSFORM>,
                                     &runStage<SH_ADAPT>, &runStage<SH_DESUGAR>};
    if (!ctx->protect([&] {
            require(!ctx->running, "configuration locked during compilation or callbacks");
            require(sh_policy_allows(ctx, SH_ALLOW_SCRIPTS), "scripts denied by trust policy");
            require(rawPhase >= SH_ANALYZE && rawPhase <= SH_DESUGAR && script, "invalid Lua stage");
            ctx->luaStages.emplace_back(script);
        }))
        return 0;
    if (sh_add_pass(ctx, phase, callbacks[rawPhase], &ctx->luaStages.back())) return 1;
    ctx->luaStages.pop_back();
    return 0;
}
