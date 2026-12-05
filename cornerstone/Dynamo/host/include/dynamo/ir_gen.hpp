#ifndef DYNAMO_A03_IR_GEN_HPP
#define DYNAMO_A03_IR_GEN_HPP

// ===========================================================================
// A03 — generic IR generation, builders, type checking and structural
// verification.  Header-only, C++20, depends ONLY on <dynamo/semantic.hpp>.
//
// EVERYTHING is driven by dynamo::sem::SemanticModel declarations
// (OperationDecl / Operand / TypeConstraint / representation tag).  There is
// deliberately NO hardcoded Dynamo C++ opcode catalogue and NO switch on
// hardcoded opcodes: a newly declared operation (e.g. the whole `wave`
// dialect) is emitted purely from its declaration.  The representation tag
// (wave / linear / tree / graph / stack / register / custom) is read but
// NEVER branched on — every representation uses the same code path.
//
// Prior art bound (documented, NOT reimplemented) — see A03-interface.md:
//   * cornerstone/LLSynth     : language-tool generation from a specification
//   * cornerstone/Amalgam8    : staged DSL emission of header-only C11 APIs
//   * cornerstone/Cephyr      : C11 code emission over machine IR
//   * tourchstone/xbind       : FFI surface for generated C11 ABI headers
// This module is only Dynamo's composition glue over the frozen semantic
// model; it does not copy those Pebbles' algorithms.
// ===========================================================================

#include <dynamo/detail/c11_scalar.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace dynamo {
namespace sem {
namespace a03 {

struct GenResult {
    bool ok = false;
    std::string c11_header;
    std::vector<std::string> errors;
};

// --------------------------------------------------------------------------
// Deterministic string helpers (all outputs are reproducible byte-for-byte).
// --------------------------------------------------------------------------
inline std::string c_escape(std::string_view s) {
    std::string r;
    for (unsigned char c : s) {
        switch (c) {
        case '"':  r += "\\\""; break;
        case '\\': r += "\\\\"; break;
        case '\n': r += "\\n"; break;
        case '\r': r += "\\r"; break;
        case '\t': r += "\\t"; break;
        default:
            if (c < 0x20 || c >= 0x7f || c == '?') {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\%03o", static_cast<unsigned>(c));
                r += buf;
            }
            else r += static_cast<char>(c);
        }
    }
    return r;
}

inline std::string hex_of(std::uint64_t v) {
    static const char *digits = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 15; i >= 0; --i) { s[static_cast<std::size_t>(i)] = digits[v & 0xfu]; v >>= 4; }
    return s;
}

inline std::string sanitize_lower(std::string_view s) {
    std::string r;
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) r += static_cast<char>(c);
        else if (c >= 'A' && c <= 'Z') r += static_cast<char>(c - 'A' + 'a');
        else r += '_';
    }
    if (r.empty()) r = "model";
    return r;
}

inline std::string to_upper(std::string s) {
    for (char &c : s) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

inline void str_replace(std::string &hay, std::string_view needle, std::string_view repl) {
    if (needle.empty()) return;
    std::string out;
    std::size_t pos = 0, last = 0;
    while ((pos = hay.find(needle, last)) != std::string::npos) {
        out.append(hay, last, pos - last);
        out.append(repl);
        last = pos + needle.size();
    }
    out.append(hay, last, std::string::npos);
    hay = std::move(out);
}

// One descriptor line per declared operation.
inline std::string descriptor_line(const OperationDecl &o) {
    return o.name + " | opcode=" + std::to_string(o.id()) +
           " | operands=" + std::to_string(o.operands.size()) +
           " | results=" + std::to_string(o.results.size()) +
           " | repr=" + o.representation;
}

inline std::vector<std::string> operation_descriptors(const SemanticModel &m) {
    std::vector<std::string> v;
    v.reserve(m.size());
    for (const auto &o : m.operations()) v.push_back(descriptor_line(o));
    return v;
}

// --------------------------------------------------------------------------
// generate_c11 — emits a full, standalone, compilable C11 header derived
// ENTIRELY from the model's OperationDecl list.  No hardcoded opcodes.
// --------------------------------------------------------------------------
inline GenResult generate_c11(const SemanticModel &m) {
    GenResult result;
    const auto &ops = m.operations();

    // Conservative rejection of unsupported/empty constructs (instruction 79).
    if (ops.empty()) {
        result.errors.push_back("model declares no operations; refusing to emit an empty C11 descriptor table");
        return result;
    }
    std::set<std::uint64_t> ids;
    for (const auto &o : ops) {
        if (o.name.empty() || o.name.find('\0') != std::string::npos ||
            o.representation.find('\0') != std::string::npos ||
            !o.id() || !ids.insert(o.id()).second ||
            o.operands.size() > 4096 || o.results.size() > 4096) {
            result.errors.push_back("unrepresentable operation name, ID, or arity: " + o.name);
            return result;
        }
    }

    // Compute the widest operand/result slot count across ALL declarations.
    std::size_t max_slots = 1;
    for (const auto &o : ops) {
        max_slots = std::max(max_slots, o.operands.size());
        max_slots = std::max(max_slots, o.results.size());
    }

    const std::uint64_t hash = m.canonical_hash();
    // semantic-model/v1's semantic hash omits type constraints. The wire
    // format also binds the concrete schema, including in-memory width sets.
    std::string wire_schema = m.to_json();
    for (const auto &op : ops) {
        for (const auto &constraint : op.constraints) {
            wire_schema += '|';
            for (const auto width : constraint.widths)
                wire_schema += std::to_string(width) + ',';
        }
    }
    const std::uint64_t wire_hash = stable_id(wire_schema);
    const std::string h8 = hex_of(hash).substr(0, 8);
    const std::string pfx = "dyn_a03_" + sanitize_lower(m.name()) + "_" + h8 + "_";
    const std::string upfx = to_upper(pfx);
    const std::string guard = "DYNAMO_A03_GEN_" + to_upper(sanitize_lower(m.name())) + "_" +
                             to_upper(h8) + "_H";

    std::map<std::string, std::size_t> types;
    for (const auto &op : ops) {
        for (const auto &arg : op.operands) types.emplace(arg.type.to_string(), 0);
        for (const auto &res : op.results) types.emplace(res.type.to_string(), 0);
    }
    std::ostringstream type_defs;
    std::ostringstream typed_inputs;
    std::size_t type_id = 0;
    for (auto &[name, index] : types) {
        index = ++type_id;
        const auto wrapper = pfx + "type_" + sanitize_lower(name) + "_" + std::to_string(index);
        type_defs << "typedef struct { uint32_t handle; } " << wrapper << ";\n";
        typed_inputs << "static inline " << wrapper << ' ' << wrapper << "_input("
                     << pfx << "program *p) {\n    " << wrapper << " value = { "
                     << pfx << "declare_typed_input(p, " << index << ") };\n    return value;\n}\n";
    }
    auto c_type = [&](const Type &t) {
        const auto name = t.to_string();
        return pfx + "type_" + sanitize_lower(name) + "_" + std::to_string(types.at(name));
    };

    // Descriptor comment block: one countable "A03-DESC" line per operation.
    std::string descs;
    {
        std::ostringstream b;
        auto lines = operation_descriptors(m);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            auto text = c_escape(lines[i]);
            str_replace(text, "*/", "* /");
            b << "/* A03-DESC " << i << ": " << text << " */\n";
        }
        descs = b.str();
        if (!descs.empty() && descs.back() == '\n') descs.pop_back();
    }

    // Descriptor table: one row PER declared operation, names from declarations.
    std::string table;
    std::ostringstream evaluators, builders;
    builders << typed_inputs.str();
    {
        std::ostringstream b;
        for (std::size_t i = 0; i < ops.size(); ++i) {
            const auto &o = ops[i];
            const auto expr = detail::scalar_body(o, pfx);
            const std::string index = std::to_string(i);
            const std::string eval = pfx + "evaluate_" + index;
            if (!expr.empty())
                evaluators << "static inline uint64_t " << eval << "(const uint64_t *args) {\n"
                           << "    (void)args;\n    return " << expr << ";\n}\n";
            b << "    { \"" << c_escape(o.name) << "\", "
              << o.id() << "ULL, "
              << o.operands.size() << ", "
              << o.results.size() << ", \""
              << c_escape(o.representation) << "\", ";
            auto emit_types = [&](const std::vector<Operand> &slots) {
                b << "{";
                if (slots.empty()) b << "0";
                for (std::size_t k = 0; k < slots.size(); ++k) {
                    if (k) b << ", ";
                    b << types.at(slots[k].type.to_string());
                }
                b << "}, ";
            };
            emit_types(o.operands);
            emit_types(o.results);
            b << (detail::constraints_hold(o) ? 1 : 0) << ", "
              << (expr.empty() ? "NULL" : eval) << " }"
              << (i + 1 < ops.size() ? ",\n" : "\n");

            builders << "static inline int " << pfx << "build_" << sanitize_lower(o.name)
                     << '_' << index << '(' << pfx << "program *p";
            for (std::size_t k = 0; k < o.operands.size(); ++k)
                builders << ", " << c_type(o.operands[k].type) << " a" << k;
            for (std::size_t k = 0; k < o.results.size(); ++k)
                builders << ", " << c_type(o.results[k].type) << " *r" << k;
            builders << ") {\n";
            if (!o.operands.empty()) {
                builders << "    const uint32_t args[] = {";
                for (std::size_t k = 0; k < o.operands.size(); ++k)
                    builders << (k ? ", " : "") << "a" << k << ".handle";
                builders << "};\n";
            }
            if (!o.results.empty())
                builders << "    uint32_t results[" << o.results.size() << "];\n";
            builders << "    int status = " << pfx << "emit_checked(p, &" << pfx
                     << "op_desc_table[" << i << "], "
                     << (o.operands.empty() ? "NULL" : "args") << ", "
                     << (o.results.empty() ? "NULL" : "results") << ");\n";
            for (std::size_t k = 0; k < o.results.size(); ++k)
                builders << "    if (!status && r" << k << ") r" << k
                         << "->handle = results[" << k << "];\n";
            builders << "    return status;\n}\n";
        }
        table = b.str();
        if (!table.empty() && table.back() == '\n') table.pop_back();
    }

    // The C11 template.  @P@ = symbol prefix, @U@ = upper-case macro prefix.
    std::string body = R"C11(/* Auto-generated by dynamo::sem::a03::generate_c11 (module A03).
 * Model: "@NAME@"   Protocol: dynamo.semantic-model/v1   Canonical-hash: @HASH@
 *
 * Representation-independent C11 interface generated SOLELY from
 * dynamo::sem::SemanticModel OperationDecl declarations.  There is NO switch
 * on hardcoded opcodes and NO Dynamo C++ opcode catalogue: a newly declared
 * operation (e.g. the 'wave' dialect) needs no C++ opcode entry.  Every
 * representation tag (wave/linear/tree/graph/stack/register/custom) flows
 * through the SAME generator; the tag is carried in descriptors, not branched.
 *
 * Program document shape (verify_structure / type_check, C++ side):
 *   {"inputs":[{"name":"a","type":"int:32"}],
 *    "ops":[{"name":"wadd","args":["a","b"],"result":"r"}]}
 * An args entry is a string handle (a previously defined result or a named
 * input) or an integer immediate.  "result" is a handle, or an array of
 * handles for multi-result ops; it is omitted for zero-result ops.
 */
#ifndef @GUARD@
#define @GUARD@

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One descriptor line per declared operation (generated from declarations). */
@DESCS@

#define @U@MAX_SLOTS @MAXSLOTS@
#define @U@TYPE_COUNT @TYPECOUNT@
@TYPEDEFS@

static inline uint64_t @P@sign_extend(uint64_t a, unsigned width) {
    uint64_t sign = UINT64_C(1) << (width - 1);
    return (a ^ sign) - sign;
}

static inline uint64_t @P@shift(uint64_t a, uint64_t b, unsigned width, unsigned kind) {
    uint64_t mask = UINT64_MAX >> (64 - width);
    a &= mask;
    b &= mask;
    uint64_t fill = kind == 2 && (a >> (width - 1)) ? mask : 0;
    if (b >= width) return fill;
    if (kind == 0) return (a << b) & mask;
    return (a >> b) | (fill ^ (fill >> b));
}

@EVALUATORS@

/* ---- operation descriptor table: one row PER declared operation ---- */
typedef struct {
    const char *name;           /* OperationDecl::name (the opcode key) */
    uint64_t    opcode;         /* stable id = OperationDecl::id() */
    uint16_t    operand_count;
    uint16_t    result_count;
    const char *representation;/* carried generically; never switched on */
    uint32_t operand_types[@U@MAX_SLOTS];
    uint32_t result_types[@U@MAX_SLOTS];
    int constraints_hold;
    uint64_t (*evaluate)(const uint64_t *);
} @P@op_desc;

static const @P@op_desc @P@op_desc_table[] = {
@TABLE@
};

#define @U@OP_COUNT (sizeof(@P@op_desc_table) / sizeof((@P@op_desc_table)[0]))
#define @U@MAX_OPS 1024
#define @U@MAX_VALUES 4096

/* Linear-scan lookup by declaration name. NO switch on hardcoded opcodes. */
static inline const @P@op_desc *@P@lookup(const char *name) {
    if (name == NULL) return NULL;
    for (size_t i = 0; i < @U@OP_COUNT; ++i)
        if (strcmp(@P@op_desc_table[i].name, name) == 0)
            return &@P@op_desc_table[i];
    return NULL;
}
/* Linear-scan lookup by stable opcode id. NO switch. */
static inline const @P@op_desc *@P@lookup_opcode(uint64_t opcode) {
    for (size_t i = 0; i < @U@OP_COUNT; ++i)
        if (@P@op_desc_table[i].opcode == opcode)
            return &@P@op_desc_table[i];
    return NULL;
}
static inline const @P@op_desc *@P@desc_by_index(size_t i) {
    if (i >= @U@OP_COUNT) return NULL;              /* bounds */
    return &@P@op_desc_table[i];
}

typedef struct {
    uint64_t opcode;
    uint16_t operand_count;
    uint16_t result_count;
    uint32_t operands[@U@MAX_SLOTS];
    uint32_t results[@U@MAX_SLOTS];
} @P@inst;

typedef struct {
    uint64_t producer; /* producer==0 => external input */
    uint32_t type;     /* 0 is an untyped legacy input */
} @P@value;

typedef struct {
    size_t op_count;
    size_t value_count;
    size_t input_count;
    @P@inst  ops[@U@MAX_OPS];
    @P@value values[@U@MAX_VALUES];
    int error;
} @P@program;

static inline @P@program *@P@program_create(void) {
    return (@P@program *)calloc(1, sizeof(@P@program));
}
static inline void @P@program_destroy(@P@program *p) { free(p); }

/* Declare an external typed input value; returns its handle or UINT32_MAX. */
static inline uint32_t @P@declare_typed_input(@P@program *p, uint32_t type) {
    if (p == NULL || p->op_count || p->input_count != p->value_count ||
        type > @U@TYPE_COUNT) return UINT32_MAX;
    if (p->value_count >= (size_t)@U@MAX_VALUES) return UINT32_MAX;
    uint32_t h = (uint32_t)p->value_count;
    p->values[p->value_count].producer = 0;
    p->values[p->value_count].type = type;
    ++p->value_count;
    ++p->input_count;
    return h;
}
static inline uint32_t @P@declare_input(@P@program *p) {
    return @P@declare_typed_input(p, 0);
}

/* Constructor: append one op by its declaration name.
 * Checks opcode-presence (unknown name), arity, bounds and operand handles.
 * Returns 0 on success, negative error code otherwise. */
static inline int @P@emit(@P@program *p, const char *name,
                          const uint32_t *operand_handles, size_t nops,
                          uint32_t *result_handles_out, size_t nres_cap) {
    if (p == NULL) return -1;
    const @P@op_desc *d = @P@lookup(name);
    if (d == NULL) { p->error = 1; return -1; }                  /* unknown opcode */
    if (nops != (size_t)d->operand_count) { p->error = 2; return -2; } /* arity */
    if (d->result_count > @U@MAX_SLOTS || d->operand_count > @U@MAX_SLOTS) {
        p->error = 4; return -4;                                  /* bounds */
    }
    if ((size_t)d->result_count > nres_cap) { p->error = 3; return -3; }/* caller buffer bounds */
    if (p->op_count >= (size_t)@U@MAX_OPS) { p->error = 4; return -4; }
    if (p->value_count > (size_t)@U@MAX_VALUES - d->result_count) { p->error = 4; return -4; }
    if (nops > 0 && operand_handles == NULL) { p->error = 5; return -5; }
    for (size_t k = 0; k < nops; ++k)
        if (operand_handles[k] >= p->value_count) { p->error = 5; return -5; } /* missing handle */
    @P@inst *in = &p->ops[p->op_count++];
    in->opcode = d->opcode;
    in->operand_count = d->operand_count;
    in->result_count = d->result_count;
    for (size_t k = 0; k < nops; ++k) in->operands[k] = operand_handles[k];
    for (size_t k = 0; k < d->result_count; ++k) {
        uint32_t h = (uint32_t)p->value_count;
        p->values[p->value_count].producer = d->opcode;
        p->values[p->value_count].type = d->result_types[k];
        ++p->value_count;
        in->results[k] = h;
        if (result_handles_out != NULL) result_handles_out[k] = h;
    }
    p->error = 0;
    return 0;
}

static inline int @P@emit_checked(@P@program *p, const @P@op_desc *d,
                                  const uint32_t *args, uint32_t *results) {
    if (!p || !d || @P@lookup_opcode(d->opcode) != d) return -1;
    if (!d->constraints_hold || (d->operand_count && !args)) {
        p->error = 6;
        return -6;
    }
    for (size_t k = 0; k < d->operand_count; ++k) {
        if (args[k] >= p->value_count || args[k] >= @U@MAX_VALUES ||
            p->values[args[k]].type != d->operand_types[k]) {
            p->error = 6;
            return -6;
        }
    }
    return @P@emit(p, d->name, args, d->operand_count, results, d->result_count);
}

@BUILDERS@

/* ---- accessors (all bounds-checked) ---- */
static inline size_t @P@op_count(const @P@program *p) { return p ? p->op_count : 0; }
static inline size_t @P@value_count(const @P@program *p) { return p ? p->value_count : 0; }
static inline const @P@inst *@P@op_at(const @P@program *p, size_t i) {
    if (p == NULL || i >= p->op_count || i >= @U@MAX_OPS) return NULL;
    return &p->ops[i];
}
static inline const @P@op_desc *@P@desc_at(const @P@program *p, size_t i) {
    const @P@inst *in = @P@op_at(p, i);
    return in ? @P@lookup_opcode(in->opcode) : NULL;
}
static inline const char *@P@name_at(const @P@program *p, size_t i) {
    const @P@op_desc *d = @P@desc_at(p, i);
    return d ? d->name : NULL;
}
static inline uint16_t @P@operand_count_at(const @P@program *p, size_t i) {
    const @P@inst *in = @P@op_at(p, i);
    return in ? in->operand_count : 0;
}
static inline uint32_t @P@operand_at(const @P@program *p, size_t i, size_t k) {
    const @P@inst *in = @P@op_at(p, i);
    if (in == NULL || k >= in->operand_count || k >= @U@MAX_SLOTS) return UINT32_MAX;
    return in->operands[k];
}
static inline uint32_t @P@result_at(const @P@program *p, size_t i, size_t k) {
    const @P@inst *in = @P@op_at(p, i);
    if (in == NULL || k >= in->result_count || k >= @U@MAX_SLOTS) return UINT32_MAX;
    return in->results[k];
}
static inline uint64_t @P@value_producer(const @P@program *p, uint32_t h) {
    if (p == NULL || h >= p->value_count || h >= @U@MAX_VALUES) return 0;
    return p->values[h].producer;
}
static inline int @P@last_error(const @P@program *p) { return p ? p->error : -1; }

/* ---- structural verifier: bounds / arity / opcode-presence / operand handles ---- */
static inline int @P@verify(const @P@program *p) {
    if (p == NULL || p->op_count > @U@MAX_OPS || p->value_count > @U@MAX_VALUES ||
        p->input_count > p->value_count) return 0;
    size_t defined = p->input_count;
    for (size_t k = 0; k < defined; ++k)
        if (p->values[k].producer || p->values[k].type > @U@TYPE_COUNT) return 0;
    for (size_t i = 0; i < p->op_count; ++i) {
        const @P@inst *in = &p->ops[i];
        const @P@op_desc *d = @P@lookup_opcode(in->opcode);
        if (d == NULL) return 0;                                    /* opcode-presence */
        if (in->operand_count != d->operand_count) return 0;        /* arity */
        if (in->result_count  != d->result_count)  return 0;        /* arity */
        if (in->operand_count > @U@MAX_SLOTS ||
            in->result_count  > @U@MAX_SLOTS) return 0;             /* bounds */
        for (size_t k = 0; k < in->operand_count; ++k)
            if (in->operands[k] >= defined) return 0;               /* operand handle bounds */
        if (in->result_count > p->value_count - defined) return 0;
        for (size_t k = 0; k < in->result_count; ++k)
            if (in->results[k] != defined + k ||
                p->values[defined + k].producer != in->opcode) return 0;
        defined += in->result_count;
        if (defined > (size_t)@U@MAX_VALUES) return 0;               /* bounds */
    }
    return defined == p->value_count;
}

static inline int @P@verify_types(const @P@program *p) {
    if (!@P@verify(p)) return 0;
    for (size_t k = 0; k < p->input_count; ++k)
        if (!p->values[k].type) return 0;
    for (size_t i = 0; i < p->op_count; ++i) {
        const @P@inst *in = &p->ops[i];
        const @P@op_desc *d = @P@lookup_opcode(in->opcode);
        if (!d->constraints_hold) return 0;
        for (size_t k = 0; k < d->operand_count; ++k)
            if (p->values[in->operands[k]].type != d->operand_types[k]) return 0;
        for (size_t k = 0; k < d->result_count; ++k)
            if (p->values[in->results[k]].type != d->result_types[k]) return 0;
    }
    return 1;
}

/* Execute the total scalar subset. Scratch is private; only the selected
 * result is published, and only on success. */
static inline int @P@execute(const @P@program *p, const uint64_t *inputs,
                            size_t count, uint32_t result, uint64_t *out) {
    if (!@P@verify_types(p) || count != p->input_count || (count && !inputs) ||
        !out || result < count || result >= p->value_count) return -1;
    for (size_t i = 0; i < p->op_count; ++i)
        if (!@P@desc_at(p, i)->evaluate) return -2;
    uint64_t values[@U@MAX_VALUES], args[@U@MAX_SLOTS];
    for (size_t k = 0; k < count; ++k) values[k] = inputs[k];
    for (size_t i = 0; i < p->op_count; ++i) {
        const @P@inst *in = &p->ops[i];
        for (size_t k = 0; k < in->operand_count; ++k) args[k] = values[in->operands[k]];
        values[in->results[0]] = @P@desc_at(p, i)->evaluate(args);
    }
    *out = values[result];
    return 0;
}

typedef int (*@P@visitor)(void *, size_t, const @P@op_desc *, const @P@inst *);
static inline int @P@visit(const @P@program *p, @P@visitor visitor, void *ctx) {
    if (!visitor || !@P@verify(p)) return -1;
    for (size_t i = 0; i < p->op_count; ++i) {
        int status = visitor(ctx, i, @P@desc_at(p, i), &p->ops[i]);
        if (status) return status;
    }
    return 0;
}

/* Versioned word format: version, model ID, input count, operation count,
 * input type IDs, then [opcode, operand handles...] in program order.
 * The declaration determines every arity and result handle. Passing NULL or
 * insufficient capacity returns the required word count without writing. */
static inline size_t @P@serialize(const @P@program *p, uint64_t *out, size_t capacity) {
    if (!@P@verify_types(p)) return 0;
    size_t size = 4 + p->input_count;
    for (size_t i = 0; i < p->op_count; ++i) size += 1 + p->ops[i].operand_count;
    if (!out || capacity < size) return size;
    size_t n = 0;
    out[n++] = 1;
    out[n++] = UINT64_C(0x@WIREHASH@);
    out[n++] = p->input_count;
    out[n++] = p->op_count;
    for (size_t i = 0; i < p->input_count; ++i) out[n++] = p->values[i].type;
    for (size_t i = 0; i < p->op_count; ++i) {
        const @P@inst *in = &p->ops[i];
        out[n++] = in->opcode;
        for (size_t k = 0; k < in->operand_count; ++k) out[n++] = in->operands[k];
    }
    return size;
}

/* Decode privately; malformed input and allocation failure both return NULL. */
static inline @P@program *@P@deserialize(const uint64_t *in, size_t size) {
    if (!in || size < 4 || in[0] != 1 || in[1] != UINT64_C(0x@WIREHASH@) ||
        in[2] > @U@MAX_VALUES || in[3] > @U@MAX_OPS || in[2] > size - 4) return NULL;
    @P@program *p = @P@program_create();
    if (!p) return NULL;
    size_t n = 4;
    uint32_t args[@U@MAX_SLOTS];
    for (size_t i = 0; i < in[2]; ++i) {
        if (!in[n] || in[n] > @U@TYPE_COUNT) goto invalid;
        if (@P@declare_typed_input(p, (uint32_t)in[n++]) == UINT32_MAX) goto invalid;
    }
    for (size_t i = 0; i < in[3]; ++i) {
        if (n == size) goto invalid;
        const @P@op_desc *d = @P@lookup_opcode(in[n++]);
        if (!d || d->operand_count > size - n) goto invalid;
        for (size_t k = 0; k < d->operand_count; ++k) {
            if (in[n] >= p->value_count) goto invalid;
            args[k] = (uint32_t)in[n++];
        }
        if (@P@emit_checked(p, d, args, NULL)) goto invalid;
    }
    if (n == size) return p;
invalid:
    @P@program_destroy(p);
    return NULL;
}

#ifdef __cplusplus
}
#endif

#endif /* @GUARD@ */
)C11";

    str_replace(body, "@GUARD@", guard);
    str_replace(body, "@HASH@", hex_of(hash));
    str_replace(body, "@WIREHASH@", hex_of(wire_hash));
    str_replace(body, "@MAXSLOTS@", std::to_string(max_slots));
    str_replace(body, "@TYPECOUNT@", std::to_string(type_id));
    str_replace(body, "@U@", upfx);
    str_replace(body, "@P@", pfx);
    // Expand template substitutions only; user strings can contain '@...@'.
    const std::map<std::string, std::string> content = {
        {"@NAME@", sanitize_lower(m.name())}, {"@DESCS@", descs}, {"@TABLE@", table},
        {"@TYPEDEFS@", type_defs.str()}, {"@EVALUATORS@", evaluators.str()},
        {"@BUILDERS@", builders.str()}};
    std::string expanded;
    std::size_t start = 0;
    while (true) {
        const auto open = body.find('@', start);
        if (open == std::string::npos) break;
        const auto close = body.find('@', open + 1);
        if (close == std::string::npos) break;
        expanded.append(body, start, open - start);
        const auto key = body.substr(open, close - open + 1);
        expanded += content.at(key);
        start = close + 1;
    }
    expanded.append(body, start, std::string::npos);

    result.ok = true;
    result.c11_header = std::move(expanded);
    return result;
}

// --------------------------------------------------------------------------
// Program-document analysis (shared code path for verify_structure/type_check).
// --------------------------------------------------------------------------
namespace detail {

struct OpUse {
    const OperationDecl *decl = nullptr;
    std::vector<Type> arg_types;   // resolved type of each argument
    std::vector<bool>  arg_is_imm; // true if an integer immediate literal
    std::string where;
};

struct Analysis {
    bool valid = true;
    std::vector<std::string> structural_errors;
    std::vector<OpUse> ops;        // populated only for structurally valid ops
};

inline Analysis analyze(const SemanticModel &m, const json::J &program) {
    Analysis a;
    std::map<std::string, Type> defs; // defined handle -> type

    // Optional typed external inputs: {"name": "...", "type": "int:32"}.
    if (program.get("inputs") && !program.array("inputs")) {
        a.valid = false;
        a.structural_errors.push_back("$.inputs: expected array");
    }
    if (const auto *inputs = program.array("inputs")) {
        for (std::size_t i = 0; i < inputs->size(); ++i) {
            const json::J &in = (*inputs)[i];
            const std::string name = in.str("name");
            const std::string where = "$.inputs[" + std::to_string(i) + "]";
            if (name.empty()) {
                a.valid = false;
                a.structural_errors.push_back(where + ": missing handle name");
                continue;
            }
            const std::string tstr = in.get("type") ? in.str("type") : "int:32";
            try {
                Type type = type_from_string(tstr);
                if (type.to_string() != tstr)
                    throw std::runtime_error("noncanonical type");
                if (!defs.emplace(name, std::move(type)).second) {
                    a.valid = false;
                    a.structural_errors.push_back(where + ": duplicate handle '" + name + "'");
                }
            } catch (const std::runtime_error &) {
                a.valid = false;
                a.structural_errors.push_back(where + ": invalid input type '" + tstr + "'");
            }
        }
    }

    const auto *ops = program.array("ops");
    if (!ops) {
        a.valid = false;
        a.structural_errors.push_back("$.ops: missing or not an array (bounds/shape)");
        return a;
    }

    for (std::size_t i = 0; i < ops->size(); ++i) {
        const json::J &op = (*ops)[i];
        const std::string where = "$.ops[" + std::to_string(i) + "]";

        // opcode-presence: 'name' must be a present, non-empty string.
        const json::J *namej = op.get("name");
        if (!namej || namej->k != json::J::K::Str || namej->s.empty()) {
            a.valid = false;
            a.structural_errors.push_back(where + ": missing opcode name (opcode-presence)");
            continue;
        }
        const std::string &name = namej->s;
        const OperationDecl *d = m.find(name);
        if (!d) {
            a.valid = false;
            a.structural_errors.push_back(where + ": unknown op '" + name + "'");
            continue;
        }

        // arity: args must be an array whose size equals the declared operand count.
        const auto *args = op.array("args");
        if (!args) {
            a.valid = false;
            a.structural_errors.push_back(where + ": missing args array");
            continue;
        }
        if (args->size() != d->operands.size()) {
            a.valid = false;
            a.structural_errors.push_back(where + ": wrong arity (got " +
                std::to_string(args->size()) + ", expected " +
                std::to_string(d->operands.size()) + ")");
            continue;
        }

        OpUse u;
        u.decl = d;
        u.where = where;
        for (std::size_t k = 0; k < args->size(); ++k) {
            const json::J &arg = (*args)[k];
            const Type &expected = d->operands[k].type;
            if (arg.k == json::J::K::Str) {
                auto it = defs.find(arg.s);
                if (it == defs.end()) {
                    a.valid = false;
                    a.structural_errors.push_back(where + ": missing handle '" + arg.s + "'");
                    u.arg_types.push_back(expected); // placeholder; structure already invalid
                    u.arg_is_imm.push_back(false);
                } else {
                    u.arg_types.push_back(it->second);
                    u.arg_is_imm.push_back(false);
                }
            } else if (arg.k == json::J::K::Int) {
                // Integer immediate: typed as the operand's declared type.
                u.arg_types.push_back(expected);
                u.arg_is_imm.push_back(true);
            } else {
                a.valid = false;
                a.structural_errors.push_back(where + ".args[" + std::to_string(k) +
                                               "]: invalid arg kind (expected handle or immediate)");
                u.arg_types.push_back(expected);
                u.arg_is_imm.push_back(false);
            }
        }

        // result handle(s): define new handles with the declared result types.
        const std::size_t nres = d->results.size();
        const json::J *resj = op.get("result");
        std::vector<std::string> handles;
        if (nres == 0) {
            if (resj && (resj->k != json::J::K::Arr || !resj->arr.empty())) {
                a.valid = false;
                a.structural_errors.push_back(where + ": operation has no results");
            }
        } else if (!resj) {
            a.valid = false;
            a.structural_errors.push_back(where + ": missing result handle");
        } else if (nres == 1 && resj->k == json::J::K::Str) {
            handles.push_back(resj->s);
        } else if (resj->k == json::J::K::Arr) {
            for (const auto &x : resj->arr) {
                if (x.k != json::J::K::Str) {
                    a.valid = false;
                    a.structural_errors.push_back(where + ": result handle is not a string");
                } else {
                    handles.push_back(x.s);
                }
            }
            if (handles.size() != nres) {
                a.valid = false;
                a.structural_errors.push_back(where + ": wrong result count (got " +
                    std::to_string(handles.size()) + ", expected " + std::to_string(nres) + ")");
            }
        } else {
            a.valid = false;
            a.structural_errors.push_back(where + ": missing/invalid result handle");
        }
        for (std::size_t k = 0; k < handles.size() && k < nres; ++k) {
            if (handles[k].empty()) {
                a.valid = false;
                a.structural_errors.push_back(where + ": empty result handle");
                continue;
            }
            if (!defs.emplace(handles[k], d->results[k].type).second) {
                a.valid = false;
                a.structural_errors.push_back(where + ": duplicate result handle '" + handles[k] + "'");
            }
        }

        a.ops.push_back(std::move(u));
    }
    return a;
}

} // namespace detail

// verify_structure: rejects unknown op names, wrong arity, missing handles,
// missing opcode/result, and malformed shape.  Representation-independent.
inline bool verify_structure(const SemanticModel &m, const json::J &program) {
    return detail::analyze(m, program).valid;
}

// type_check: structural verification PLUS type-consistency of every handle
// use against the declared operand types, PLUS the declared TypeConstraints
// (Equal / SameWidth / Integer / WidthIn / Distinct).  Representation-
// independent; the same code path for every representation tag.
inline ValidationReport type_check(const SemanticModel &m, const json::J &program) {
    ValidationReport rep;
    detail::Analysis a = detail::analyze(m, program);

    if (!a.valid) {
        for (const auto &e : a.structural_errors)
            rep.issues.push_back({e, "structural verification failed", true});
        return rep;
    }

    for (const auto &u : a.ops) {
        const OperationDecl *d = u.decl;

        // Per-operand type consistency. Immediate literals are bit patterns,
        // so only a scalar integral slot can accept them.
        for (std::size_t k = 0; k < u.arg_types.size(); ++k) {
            const Type &got = u.arg_types[k];
            const Type &exp = d->operands[k].type;
            if (u.arg_is_imm[k] && !detail::scalar_width(exp)) {
                rep.issues.push_back({u.where + ".args[" + std::to_string(k) + "]",
                                      "integer immediate requires a scalar integral operand", true});
            } else if (got != exp) {
                rep.issues.push_back({
                    u.where + ".args[" + std::to_string(k) + "]",
                    "type-inconsistent use: operand '" + d->operands[k].name +
                        "' expects " + exp.to_string() + " but handle has " + got.to_string(),
                    true});
            }
        }

        // Declared type constraints over operand indices.
        for (const auto &c : d->constraints) {
            std::vector<Type> ts;
            bool range_ok = true;
            for (unsigned ix : c.indices) {
                if (ix >= u.arg_types.size()) { range_ok = false; break; }
                ts.push_back(u.arg_types[ix]);
            }
            if (!range_ok) {
                rep.issues.push_back({u.where, "constraint index out of range", true});
                continue;
            }
            auto integral = [](const Type &t) {
                return t.kind == TypeKind::Int || t.kind == TypeKind::Bits;
            };
            switch (c.kind) {
            case TypeConstraint::Kind::Equal:
                for (std::size_t j = 1; j < ts.size(); ++j)
                    if (ts[j] != ts[0])
                        rep.issues.push_back({u.where, "type constraint " + c.to_string() +
                            " violated", true});
                break;
            case TypeConstraint::Kind::SameWidth:
                for (std::size_t j = 1; j < ts.size(); ++j)
                    if (ts[j].width != ts[0].width)
                        rep.issues.push_back({u.where, "type constraint SameWidth violated", true});
                break;
            case TypeConstraint::Kind::Integer:
                for (const auto &t : ts)
                    if (!integral(t))
                        rep.issues.push_back({u.where, "type constraint Integer violated", true});
                break;
            case TypeConstraint::Kind::WidthIn:
                if (!c.widths.empty())
                    for (const auto &t : ts)
                        if (std::find(c.widths.begin(), c.widths.end(), t.width) == c.widths.end())
                            rep.issues.push_back({u.where, "type constraint WidthIn violated", true});
                break;
            case TypeConstraint::Kind::Distinct:
                for (std::size_t j = 0; j < ts.size(); ++j)
                    for (std::size_t k = j + 1; k < ts.size(); ++k)
                        if (ts[j] == ts[k])
                            rep.issues.push_back({u.where, "type constraint Distinct violated", true});
                break;
            }
        }
    }
    return rep;
}

} // namespace a03
} // namespace sem
} // namespace dynamo

#endif // DYNAMO_A03_IR_GEN_HPP
