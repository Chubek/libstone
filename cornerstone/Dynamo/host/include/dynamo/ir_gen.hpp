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

#include <dynamo/semantic.hpp>

#include <algorithm>
#include <cstdint>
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
            if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\x%02x", c); r += buf; }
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
    for (const auto &o : ops) {
        if (o.name.empty()) {
            result.errors.push_back("operation with empty name; cannot emit a descriptor");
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
    const std::string h8 = hex_of(hash).substr(0, 8);
    const std::string pfx = "dyn_a03_" + sanitize_lower(m.name()) + "_" + h8 + "_";
    const std::string upfx = to_upper(pfx);
    const std::string guard = "DYNAMO_A03_GEN_" + to_upper(sanitize_lower(m.name())) + "_" +
                             to_upper(h8) + "_H";

    // Descriptor comment block: one countable "A03-DESC" line per operation.
    std::string descs;
    {
        std::ostringstream b;
        auto lines = operation_descriptors(m);
        for (std::size_t i = 0; i < lines.size(); ++i)
            b << "/* A03-DESC " << i << ": " << lines[i] << " */\n";
        descs = b.str();
        if (!descs.empty() && descs.back() == '\n') descs.pop_back();
    }

    // Descriptor table: one row PER declared operation, names from declarations.
    std::string table;
    {
        std::ostringstream b;
        for (std::size_t i = 0; i < ops.size(); ++i) {
            const auto &o = ops[i];
            b << "    { \"" << c_escape(o.name) << "\", "
              << o.id() << "ULL, "
              << o.operands.size() << ", "
              << o.results.size() << ", \""
              << c_escape(o.representation) << "\" }"
              << (i + 1 < ops.size() ? ",\n" : "\n");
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

/* ---- operation descriptor table: one row PER declared operation ---- */
typedef struct {
    const char *name;           /* OperationDecl::name (the opcode key) */
    uint64_t    opcode;         /* stable id = OperationDecl::id() */
    uint16_t    operand_count;
    uint16_t    result_count;
    const char *representation;/* carried generically; never switched on */
} @P@op_desc;

static const @P@op_desc @P@op_desc_table[] = {
@TABLE@
};

#define @U@OP_COUNT (sizeof(@P@op_desc_table) / sizeof((@P@op_desc_table)[0]))
#define @U@MAX_SLOTS @MAXSLOTS@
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

typedef struct { uint64_t producer; } @P@value;      /* producer==0 => external input */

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
static inline uint32_t @P@declare_input(@P@program *p) {
    if (p == NULL) return UINT32_MAX;
    if (p->value_count >= (size_t)@U@MAX_VALUES) return UINT32_MAX;
    uint32_t h = (uint32_t)p->value_count;
    p->values[p->value_count].producer = 0;
    ++p->value_count;
    ++p->input_count;
    return h;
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
    if (p->value_count + d->result_count > (size_t)@U@MAX_VALUES) { p->error = 4; return -4; }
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
        ++p->value_count;
        in->results[k] = h;
        if (result_handles_out != NULL) result_handles_out[k] = h;
    }
    p->error = 0;
    return 0;
}

/* ---- accessors (all bounds-checked) ---- */
static inline size_t @P@op_count(const @P@program *p) { return p ? p->op_count : 0; }
static inline size_t @P@value_count(const @P@program *p) { return p ? p->value_count : 0; }
static inline const @P@inst *@P@op_at(const @P@program *p, size_t i) {
    if (p == NULL || i >= p->op_count) return NULL;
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
    if (in == NULL || k >= in->operand_count) return UINT32_MAX;
    return in->operands[k];
}
static inline uint32_t @P@result_at(const @P@program *p, size_t i, size_t k) {
    const @P@inst *in = @P@op_at(p, i);
    if (in == NULL || k >= in->result_count) return UINT32_MAX;
    return in->results[k];
}
static inline uint64_t @P@value_producer(const @P@program *p, uint32_t h) {
    if (p == NULL || h >= p->value_count) return 0;
    return p->values[h].producer;
}
static inline int @P@last_error(const @P@program *p) { return p ? p->error : -1; }

/* ---- structural verifier: bounds / arity / opcode-presence / operand handles ---- */
static inline int @P@verify(const @P@program *p) {
    if (p == NULL) return 0;
    size_t defined = p->input_count;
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
        for (size_t k = 0; k < in->result_count; ++k)
            if (in->results[k] != defined + k) return 0;            /* fresh consecutive handles */
        defined += in->result_count;
        if (defined > (size_t)@U@MAX_VALUES) return 0;               /* bounds */
    }
    if (defined > p->value_count) return 0;                          /* bounds */
    return 1;
}

#ifdef __cplusplus
}
#endif

#endif /* @GUARD@ */
)C11";

    str_replace(body, "@GUARD@", guard);
    str_replace(body, "@NAME@", m.name());
    str_replace(body, "@HASH@", hex_of(hash));
    str_replace(body, "@MAXSLOTS@", std::to_string(max_slots));
    str_replace(body, "@DESCS@", descs);
    str_replace(body, "@TABLE@", table);
    str_replace(body, "@U@", upfx);
    str_replace(body, "@P@", pfx);

    result.ok = true;
    result.c11_header = std::move(body);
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
    if (const auto *inputs = program.array("inputs")) {
        for (std::size_t i = 0; i < inputs->size(); ++i) {
            const json::J &in = (*inputs)[i];
            const std::string name = in.str("name");
            const std::string tstr = in.str("type", "int:32");
            Type t;
            try { t = type_from_string(tstr); }
            catch (...) { t = t_custom("<unknown>"); }
            if (name.empty()) {
                a.valid = false;
                a.structural_errors.push_back("$.inputs[" + std::to_string(i) + "]: missing handle name");
            } else {
                defs[name] = t;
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
            // No results expected; a present non-empty result is tolerated but ignored.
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
            defs[handles[k]] = d->results[k].type;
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

        // Per-operand type consistency: a handle's type must equal the type
        // declared for that operand.  Immediates are consistent by construction.
        for (std::size_t k = 0; k < u.arg_types.size(); ++k) {
            if (u.arg_is_imm[k]) continue;
            const Type &got = u.arg_types[k];
            const Type &exp = d->operands[k].type;
            if (got != exp) {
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
