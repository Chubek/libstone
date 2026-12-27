#pragma once

// Optional, language-neutral export SDK. This header requires Firestone and
// the MLVM dialect/syntax libraries; neither exports native machine code.
#include <shiba30/sdk.hpp>
#include <shiba30_ir.h>
#include <libfront/ASTVerifier.hpp>
#include <libfront/ASTSerializer.hpp>
#include <libir/SimpleSSAGraph.hpp>
#include <MLVM/dialect/registry.hpp>
#include <MLVM/syntax/module.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace shiba30::frontend_ir {
namespace front = ::firestone::front;
namespace fir = ::firestone::ir;

// Structural validation is not a language-semantic proof. Consumers may
// inspect explicitly unchecked products but a checked lowering requires the
// current semantic provider to report CHECKED.
enum class export_policy { structural_only, require_checked, checked=require_checked };
inline void enforce(export_policy policy, sh_semantic_state state) {
    if (policy == export_policy::require_checked && state != SH_SEMANTIC_CHECKED)
        throw error(std::string("frontend IR requires checked semantics; current status is ") +
                    sh_semantic_state_name(state));
    if (policy != export_policy::require_checked && policy != export_policy::structural_only)
        throw error("invalid frontend IR export policy");
}
struct physical_interval { size_t begin=0, end=0;
    friend bool operator==(const physical_interval&,const physical_interval&) = default; };


struct source_span {
    sh_id node = SH_NONE;
    std::string prepared_file;
    size_t begin = 0, end = 0;
    std::string logical_file;
    size_t logical_line = 0;
    // Exact interval in the original input to sh_compile, when available.
    // Not a location in an included file and not a guessed source edit.
    std::optional<physical_interval> original;
    friend bool operator==(const source_span&, const source_span&) = default;
};

// Origins are either a reachable source node or explicitly synthesized with
// a reason. Offsets always refer to the prepared buffer, not logical includes.
struct origin {
    sh_id node = SH_NONE;
    std::string reason;
    static origin from(sh_id id) {
        if (id == SH_NONE) throw error("invalid source node origin");
        return {id, {}};
    }
    static origin synthetic(std::string why) {
        if (why.empty() || why.find('\0') != std::string::npos || why.size() > 4096)
            throw error("invalid synthetic origin reason");
        return {SH_NONE, std::move(why)};
    }
};
struct provenance {
    origin source;
    std::optional<source_span> span;
};

class source_snapshot {
    const sh_context* context_ = nullptr; // identity only; never dereferenced
    uint64_t revision_ = 0;
    sh_semantic_state status_ = SH_SEMANTIC_NOT_RUN;
    std::string prepared_;
    std::map<sh_id, source_span> spans_;
    source_snapshot() = default;
    friend class checked_ast;
    friend class snapshot_access;
public:
    const std::string& prepared() const noexcept { return prepared_; }
    uint64_t revision() const noexcept { return revision_; }
    sh_semantic_state semantic_status() const noexcept { return status_; }
    bool semantics_checked() const noexcept { return status_ == SH_SEMANTIC_CHECKED; }
    void require(export_policy policy) const { enforce(policy,status_); }
    const std::map<sh_id, source_span>& spans() const noexcept { return spans_; }
    provenance resolve(origin from) const {
        if (from.node == SH_NONE) {
            (void)origin::synthetic(from.reason);
            return {std::move(from), std::nullopt};
        }
        if (!from.reason.empty()) throw error("node origin cannot also be synthetic");
        auto it = spans_.find(from.node);
        if (it == spans_.end()) throw error("origin does not identify a reachable source node");
        return {std::move(from), it->second};
    }
    // The returned export can outlive its context for inspection. Publishing it
    // back requires that the originating context remain alive, with the
    // same translation revision.
    bool current(const sh_context* c) const {
        if (!c || c != context_ || sh_semantic_revision(c) != revision_ ||
            sh_semantic_status(c) != status_) return false;
        size_t length = 0;
        const char* text = sh_source(c, &length);
        if ((!text && length) || length != prepared_.size()) return false;
        return !length || std::string_view(text, length) == prepared_;
    }
};

class checked_ast {
    front::Node root_;
    source_snapshot source_;
    friend class snapshot_access;
    checked_ast() = default;
public:
    const front::Node& root() const noexcept { return root_; }
    const source_snapshot& source() const noexcept { return source_; }
    // LF1 is LibFront's real length-prefixed AST interchange format.
    std::string serialize(front::Limits limits = {}) const {
        return front::serialize(root_, limits);
    }
};

class snapshot_access {
public:
    static checked_ast capture(const sh_context* c, const front::Contract& contract,
                               std::string prepared_file, front::Limits limits) {
        if (!c || prepared_file.empty() || prepared_file.find('\0') != std::string::npos)
            throw error("invalid AST export context/name");
        const auto root = sh_root(c, SH_AST);
        if (root == SH_NONE) throw error("no AST to export");
        checked_ast out;
        out.source_.context_ = c;
        out.source_.revision_ = sh_semantic_revision(c);
        out.source_.status_ = sh_semantic_status(c);
        size_t size = 0;
        const char* input = sh_source(c, &size);
        if ((!input && size) || size > 64u * 1024u * 1024u)
            throw error("prepared AST source exceeds export limits");
        if (size) out.source_.prepared_.assign(input, size);
        const auto original_limits = limits;
        // Explicit depth bound also caps this C++ traversal stack. Nodes
        // cannot be shared or cyclic; ASTs are trees in the Shiba contract.
        if (limits.depth > 512 || limits.nodes > 1000000)
            throw error("AST export limits exceed safe maximum");
        std::set<sh_id> seen;
        size_t payload_bytes = 0;
        auto work = [&](auto&& self, sh_id id, size_t depth) -> front::Node {
            if (depth > limits.depth || !limits.nodes--)
                throw error("AST export traversal budget exceeded");
            if (!seen.insert(id).second) throw error("shared or cyclic AST node");
            sh_node n{};
            if (!sh_get(c, SH_AST, id, &n) || !n.kind || !*n.kind ||
                n.begin > n.end || n.end > size || (n.count && !n.children))
                throw error("invalid source AST node");
            if (n.count > limits.nodes) throw error("AST child count exceeds budget");
            payload_bytes += std::char_traits<char>::length(n.kind) +
                             (n.text ? std::char_traits<char>::length(n.text) : 0);
            if (payload_bytes > 64u * 1024u * 1024u)
                throw error("AST export payload budget exceeded");
            source_span span{id, prepared_file, n.begin, n.end, {}, 0, std::nullopt};
            size_t original_begin=0,original_end=0;
            if (sh_source_span(c,n.begin,n.end,&original_begin,&original_end))
                span.original=physical_interval{original_begin,original_end};
            const char* logical = nullptr; size_t line = 0;
            if (sh_location(c, n.begin, &logical, &line) && logical) {
                span.logical_file = logical; span.logical_line = line;
            }
            out.source_.spans_.emplace(id, span);
            front::Tags tags{{"shiba30.id", std::to_string(id)},
                            {"shiba30.semantic_status", sh_semantic_state_name(out.source_.status_)},
                            {"shiba30.semantic_revision", std::to_string(out.source_.revision_)}};
            if (span.original) {
                tags["shiba30.original_begin"]=std::to_string(span.original->begin);
                tags["shiba30.original_end"]=std::to_string(span.original->end);
            }
            if (!span.logical_file.empty()) {
                tags["shiba30.logical_file"] = span.logical_file;
                tags["shiba30.logical_line"] = std::to_string(span.logical_line);
            }
            front::Node node(n.kind, n.text ? n.text : "", {},
                            {prepared_file, n.begin, n.end}, std::move(tags));
            node.children.reserve(n.count);
            for (size_t i = 0; i < n.count; ++i)
                node.children.push_back(self(self, n.children[i], depth+1));
            return node;
        };
        out.root_ = work(work, root, 0);
        const auto diagnostics = front::verify_ast(out.root_, contract, original_limits);
        if (!diagnostics.empty())
            throw error("LibFront AST contract: " + diagnostics.front().message +
                        " at prepared byte " + std::to_string(diagnostics.front().span.begin));
        if (!out.source_.current(c)) throw error("translation changed during AST export");
        return out;
    }
};

// The caller declares language-specific node contracts; the toy-language
// LibFront default contract is deliberately not substituted for them.
inline checked_ast export_ast(const sh_context* c, const front::Contract& contract,
                              std::string prepared_file = "<prepared>",
                              front::Limits limits = {}) {
    return snapshot_access::capture(c, contract, std::move(prepared_file), limits);
}

enum class literal_kind { signed64, unsigned64, boolean, finite64 };
struct operation_schema {
    mlvm::dialect::OperationSchema signature;
    // MLVM verifies shape/type/SSA, but its literal tokens are untyped. A
    // profile must declare the exact literal count and domain here too.
    std::vector<literal_kind> literals;
};
struct dialect_schema {
    std::string name;
    std::vector<operation_schema> operations;
};

namespace ir_detail {
inline bool ident(std::string_view s) {
    auto alpha=[](char c){ return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_'; };
    if (s.empty() || !alpha(s.front()) || s.size()>256) return false;
    return std::all_of(s.begin()+1,s.end(),[&](char c){return alpha(c)||(c>='0'&&c<='9');});
}
inline bool qualified(std::string_view s, bool need_dot = false) {
    if (s.size()>1024) return false;
    bool dot = false;
    for (;;) {
        const auto at = s.find('.');
        if (!ident(s.substr(0,at))) return false;
        if (at == s.npos) return !need_dot || dot;
        dot=true; s.remove_prefix(at+1);
    }
}
inline bool value_name(std::string_view s) {
    return !s.empty() && s.front()=='%' && ident(s.substr(1));
}
template<class T> inline T parse_integer(std::string_view s) {
    T value{};
    auto [end, ec]=std::from_chars(s.data(),s.data()+s.size(),value);
    if (ec!=std::errc{} || end!=s.data()+s.size()) throw error("invalid bounded integer literal");
    return value;
}
inline void check_literal(std::string_view v, literal_kind k) {
    if (v.empty() || v.size()>128) throw error("invalid literal length");
    switch(k) {
    case literal_kind::signed64: (void)parse_integer<int64_t>(v); break;
    case literal_kind::unsigned64: (void)parse_integer<uint64_t>(v); break;
    case literal_kind::boolean:
        if (v!="true" && v!="false") throw error("expected true or false literal");
        break;
    case literal_kind::finite64: {
        double f{};
        const auto [end, ec]=std::from_chars(v.data(),v.data()+v.size(),f);
        if (ec!=std::errc{} || end!=v.data()+v.size() || !std::isfinite(f))
            throw error("expected finite binary64 literal");
        break;
    }
    default: throw error("unknown literal kind");
    }
}
inline std::string join(const std::vector<std::string>& xs, std::string_view sep) {
    std::string s;
    for (size_t i=0; i<xs.size(); ++i) { if (i) s+=sep; s+=xs[i]; }
    return s;
}
inline std::string line(const std::string& name, const std::vector<std::string>& results,
                         const std::vector<std::string>& operands, const std::vector<std::string>& literals,
                         const std::vector<std::string>& types_in, const std::vector<std::string>& types_out) {
    std::string s;
    if (!results.empty()) s=join(results,", ")+" = ";
    s+=name+"("+join(operands,", ")+")";
    if (!literals.empty()) s+=" ["+join(literals,", ")+"]";
    s+=" : ("+join(types_in,", ")+") -> ("+join(types_out,", ")+");";
    return s;
}
} // namespace ir_detail

// A small language-independent scalar dialect. These are explicit i64 bitvector
// semantics, not C/Pascal/Scheme language arithmetic conversions. The profile
// must establish correctness before selecting this dialect.
inline dialect_schema scalar_dialect() {
    dialect_schema d{"shiba", {}};
    auto add=[&](std::string n,std::vector<std::string> in,std::vector<std::string> out,
                 std::string effect,std::vector<literal_kind> lits={}) {
        d.operations.push_back({{"shiba."+n,std::move(in),std::move(out),0,0,{std::move(effect)}},std::move(lits)});
    };
    add("i64_const",{},{"i64"},"pure",{literal_kind::signed64});
    add("i1_const",{},{"i1"},"pure",{literal_kind::boolean});
    for (const char* n:{"i64_add_wrap","i64_sub_wrap","i64_mul_wrap"})
        add(n,{"i64","i64"},{"i64"},"pure");
    for (const char* n:{"i64_sdiv_trap","i64_srem_trap"})
        add(n,{"i64","i64"},{"i64"},"may_trap");
    for (const char* n:{"i64_eq","i64_slt"})
        add(n,{"i64","i64"},{"i1"},"pure");
    add("i64_select",{"i1","i64","i64"},{"i64"},"pure");
    add("ret_i64",{"i64"},{},"control");
    add("ret_i1",{"i1"},{},"control");
    return d;
}

class dialect_registry {
    mlvm::dialect::Registry native_;
    std::map<std::string, std::vector<literal_kind>> literals_;
public:
    dialect_registry() { add(scalar_dialect()); }
    // No implicit grammar injection: registered operations must fit MLVM's
    // currently supported flat SSA surface (no region/successor bodies).
    void add(const dialect_schema& d) {
        using namespace ir_detail;
        if (!ident(d.name) || d.operations.empty() || d.operations.size()>1024 ||
            literals_.size()+d.operations.size()>4096)
            throw error("invalid or oversized dialect");
        mlvm::dialect::DialectSchema schema{d.name,{}};
        auto new_literals=literals_;
        for (const auto& op:d.operations) {
            const auto& s=op.signature;
            if (!qualified(s.name,true) || !std::string_view(s.name).starts_with(d.name+".") ||
                s.regions || s.successors || op.literals.size()>64 ||
                s.operands.size()>64 || s.results.size()>64 || s.effects.size()>64 ||
                !std::all_of(s.operands.begin(),s.operands.end(),[](const auto& x){return qualified(x);}) ||
                !std::all_of(s.results.begin(),s.results.end(),[](const auto& x){return qualified(x);}) ||
                !std::all_of(s.effects.begin(),s.effects.end(),[](const auto& x){return qualified(x);}) ||
                !new_literals.emplace(s.name,op.literals).second)
                throw error("invalid or duplicate flat operation schema: " + s.name);
            for (auto k:op.literals)
                if (k!=literal_kind::signed64 && k!=literal_kind::unsigned64 &&
                    k!=literal_kind::boolean && k!=literal_kind::finite64)
                    throw error("unknown literal kind in schema");
            schema.operations.push_back(s);
        }
        // MLVM itself verifies namespace, duplicate and explicit effect rules.
        native_.add(schema);
        literals_.swap(new_literals);
    }
    const mlvm::dialect::Registry& native() const noexcept { return native_; }
    const auto& literal_schema(const std::string& op) const { return literals_.at(op); }
};

struct operation {
    std::string name;
    std::vector<std::string> results, operands, literals;
    origin source;
};

class verified_module;
inline verified_module verify_mlvm_text(const dialect_registry&, std::string, source_snapshot,
                                        const std::vector<origin>&,
                                        export_policy=export_policy::structural_only);
inline verified_module export_mlvm(const dialect_registry&, const std::vector<operation>&, source_snapshot,
                                   export_policy=export_policy::structural_only);

struct operation_record {
    mlvm::syntax::Operation ir;
    std::vector<std::string> effects;
    provenance source;
};
class verified_module {
    std::string text_;
    source_snapshot source_;
    std::vector<operation_record> operations_;
    verified_module(std::string t,source_snapshot s,std::vector<operation_record> ops)
        : text_(std::move(t)),source_(std::move(s)),operations_(std::move(ops)) {}
    friend verified_module verify_mlvm_text(const dialect_registry&, std::string, source_snapshot,
                                            const std::vector<origin>&, export_policy);
public:
    const std::string& text() const noexcept {return text_;}
    const source_snapshot& source() const noexcept {return source_;}
    const std::vector<operation_record>& operations() const noexcept {return operations_;}
    sh_semantic_state semantic_status() const noexcept {return source_.semantic_status();}
    bool semantics_checked() const noexcept {return source_.semantics_checked();}
};

inline verified_module verify_mlvm_text(const dialect_registry& registry, std::string text,
                                        source_snapshot source, const std::vector<origin>& origins,
                                        export_policy policy) {
    source.require(policy);
    constexpr size_t max_text=2*1024*1024;
    if (text.size()>max_text || origins.size()>4096 || text.find('\0')!=std::string::npos)
        throw error("MLVM export size limit");
    auto parsed=mlvm::syntax::parse(text,*registry.native().native_handle());
    if (parsed.operations.size()!=origins.size()) throw error("MLVM provenance/operation count mismatch");
    std::vector<operation_record> ops;
    ops.reserve(origins.size());
    for (size_t i=0;i<origins.size();++i) {
        auto& op=parsed.operations[i];
        const auto* schema=registry.native().find(op.name);
        if (!schema) throw error("MLVM operation schema unavailable");
        const auto& literals=registry.literal_schema(op.name);
        if (literals.size()!=op.literals.size()) throw error("MLVM literal arity mismatch: "+op.name);
        for (size_t l=0;l<literals.size();++l)
            try { ir_detail::check_literal(op.literals[l],literals[l]); }
            catch(const std::exception& e){throw error(op.name+": "+e.what());}
        std::vector<std::string> effects;
        for (size_t j=0;j<schema->effects.count;++j) effects.emplace_back(schema->effects.items[j]);
        ops.push_back({std::move(op),std::move(effects),source.resolve(origins[i])});
    }
    return verified_module(std::move(text),std::move(source),std::move(ops));
}

inline verified_module export_mlvm(const dialect_registry& registry, const std::vector<operation>& ops,
                                   source_snapshot source, export_policy policy) {
    source.require(policy);
    using namespace ir_detail;
    if (ops.size()>4096) throw error("MLVM operation limit");
    std::string text="module {\n";
    std::vector<origin> origins;
    origins.reserve(ops.size());
    for (const auto& op:ops) {
        if (!qualified(op.name,true) || op.results.size()>64 || op.operands.size()>64 ||
            op.literals.size()>64 ||
            !std::all_of(op.results.begin(),op.results.end(),value_name) ||
            !std::all_of(op.operands.begin(),op.operands.end(),value_name))
            throw error("invalid MLVM operation/value names");
        const auto* schema=registry.native().find(op.name);
        if (!schema) throw error("unregistered MLVM operation: "+op.name);
        const auto& ls=registry.literal_schema(op.name);
        if (ls.size()!=op.literals.size()) throw error("MLVM literal arity mismatch: "+op.name);
        for (size_t i=0;i<ls.size();++i) check_literal(op.literals[i],ls[i]);
        std::vector<std::string> in,out;
        for (size_t i=0;i<schema->operands.count;++i) in.emplace_back(schema->operands.items[i]);
        for (size_t i=0;i<schema->results.count;++i) out.emplace_back(schema->results.items[i]);
        text+="  "+line(op.name,op.results,op.operands,op.literals,in,out)+"\n";
        if (text.size()>2*1024*1024) throw error("MLVM export size limit");
        origins.push_back(op.source);
    }
    text+="}\n";
    // Independently parse actual emitted MLVM text using Tria and MLVM,
    // including explicit type signatures, unique SSA definitions and uses.
    return verify_mlvm_text(registry,std::move(text),std::move(source),origins,policy);
}

struct firestone_export {
    fir::SimpleSSAGraph graph;
    // One provenance/effect row per entry-block instruction, including return.
    // LibIR is signless: wrapping/signed/trap semantics stay as annotations
    // and this side table, rather than pretending it verifies language rules.
    std::vector<provenance> origins;
    std::vector<std::vector<std::string>> effects;
    source_snapshot source;
};

// A separately verified scalar HIR->LibIR export. Unknown custom operations,
// regions, calls, parameters and memory are deliberately rejected. Use a
// separate dialect-specific adapter for them instead of inventing semantics.
inline firestone_export export_firestone(const verified_module& input,
                                         export_policy policy=export_policy::structural_only) {
    input.source().require(policy);
    firestone_export out{{},{},{},input.source()};
    auto block=out.graph.cfg().create_block("entry");
    std::map<std::string,fir::ValueId> defs;
    bool returned=false;
    const auto type=[](const std::string& s) {
        if (s=="i64") return fir::Type::integer(64);
        if (s=="i1") return fir::Type::boolean();
        throw error("unsupported scalar LibIR type: "+s);
    };
    const std::map<std::string,fir::Opcode> arithmetic{
        {"shiba.i64_add_wrap",fir::Opcode::Add},{"shiba.i64_sub_wrap",fir::Opcode::Sub},
        {"shiba.i64_mul_wrap",fir::Opcode::Mul},{"shiba.i64_sdiv_trap",fir::Opcode::Div},
        {"shiba.i64_srem_trap",fir::Opcode::Mod},{"shiba.i64_eq",fir::Opcode::Eq},
        {"shiba.i64_slt",fir::Opcode::Lt},{"shiba.i64_select",fir::Opcode::Select}
    };
    for (const auto& row:input.operations()) {
        const auto& op=row.ir;
        if (returned) throw error("scalar operation follows return");
        std::vector<fir::Operand> args;
        for (const auto& v:op.operands) args.push_back(fir::Operand::ref(defs.at(v)));
        if (op.name=="shiba.ret_i64" || op.name=="shiba.ret_i1") {
            if (args.size()!=1) throw error("scalar return must have one operand");
            out.graph.cfg().return_value(block,args[0]); returned=true;
        } else {
            if (op.results.size()!=1 || op.result_types.size()!=1)
                throw error("unsupported scalar operation: "+op.name);
            const auto ty=type(op.result_types[0]);
            fir::Opcode code;
            if (op.name=="shiba.i64_const" || op.name=="shiba.i1_const") {
                if (op.literals.size()!=1) throw error("scalar constant literal missing");
                const auto n=op.name=="shiba.i64_const"?ir_detail::parse_integer<int64_t>(op.literals[0]):
                    int64_t(op.literals[0]=="true");
                args={fir::Operand::constant(n,ty)}; code=fir::Opcode::Constant;
            } else {
                const auto it=arithmetic.find(op.name);
                if (it==arithmetic.end()) throw error("unsupported scalar operation: "+op.name);
                code=it->second;
            }
            const auto id=out.graph.define(block,code,ty,std::move(args),op.name);
            defs.emplace(op.results[0],id);
        }
        out.origins.push_back(row.source);out.effects.push_back(row.effects);
    }
    if (!returned) throw error("scalar LibIR export requires a final return");
    const auto diagnostics=out.graph.verify();
    if (!diagnostics.empty()) throw error("LibIR SSA verification: "+diagnostics.front().message);
    return out;
}

// Expose the verified MLVM artifact as Shiba's graph/linear frontend IR.
// Instruction text includes the typed operation plus an effects comment.
// Edges go from operation to defining operand operation (as existing SH_ADAPT).
// The independently usable, canonical MLVM module is available as text().
inline void publish_graph(sh_context* ctx, const verified_module& module,
                          export_policy policy=export_policy::structural_only) {
    module.source().require(policy);
    if (!module.source().current(ctx)) throw error("stale or foreign MLVM export");
    struct instruction {std::string name,text;sh_id origin;};
    std::vector<instruction> instructions;
    struct edge {sh_id from,to;std::string name;};
    std::vector<edge> edges;
    std::map<std::string,sh_id> defs;
    for (const auto& row:module.operations()) {
        const auto& op=row.ir;
        const auto id=static_cast<sh_id>(instructions.size());
        instructions.push_back({op.name,ir_detail::line(op.name,op.results,op.operands,op.literals,
            op.operand_types,op.result_types)+" # effects="+ir_detail::join(row.effects,",")+
            (row.source.source.node==SH_NONE?" ; synthetic="+row.source.source.reason:""),
            row.source.source.node});
        for (size_t i=0;i<op.operands.size();++i)
            edges.push_back({id,defs.at(op.operands[i]),"operand:"+std::to_string(i)+":"+op.operands[i]});
        for (const auto& value:op.results) defs.emplace(value,id);
    }
    if (!sh_clear_ir(ctx)) throw error("IR clear failed");
    try {
        for (size_t i=0;i<instructions.size();++i) {
            const auto& ins=instructions[i];
            sh_instruction n{ins.name.c_str(),ins.text.c_str(),ins.origin};
            if (sh_emit(ctx,&n)!=i) throw error("IR instruction emission failed");
        }
        for (const auto& e:edges) {
            sh_edge n{e.from,e.to,e.name.c_str()};
            if (!sh_connect(ctx,&n)) throw error("IR edge emission failed");
        }
        // Copy metadata through the native ABI, not by guessing from text.
        // Reserve stable storage for all borrowed pointers before the call.
        std::vector<std::vector<const char*>> effect_names(module.operations().size());
        std::vector<sh_ir_annotation> annotations;
        annotations.reserve(module.operations().size());
        for (size_t j=0;j<module.operations().size();++j) {
            const auto& row=module.operations()[j];
            for (const auto& effect:row.effects) effect_names[j].push_back(effect.c_str());
            annotations.push_back({effect_names[j].data(),effect_names[j].size(),
                row.source.source.node==SH_NONE?row.source.source.reason.c_str():nullptr});
        }
        if (!sh_ir_mark_verified(ctx,"mlvm-flat-ssa",annotations.data(),annotations.size()))
            throw error("IR verification metadata publication failed");
    } catch (...) {
        sh_clear_ir(ctx); throw;
    }
}

// Installer for a profile's independently chosen, language-specific lowering
// callback. Store this object with the service and keep it alive as long as
// the registered context can compile. No implicit C type policy is assumed.
class graph_adapter {
    std::function<verified_module(const sh_context*)> lower_;
    export_policy policy_;
    static int invoke(sh_context* ctx,void* opaque) noexcept {
        return shiba30::detail::protect(ctx,[&]{
            const auto& self=*static_cast<const graph_adapter*>(opaque);
            // Fail before executing user lowering if semantic checking was
            // skipped or incomplete, unless inspection was explicitly selected.
            enforce(self.policy_,sh_semantic_status(ctx));
            publish_graph(ctx,self.lower_(ctx),self.policy_);
        });
    }
public:
    using lowering = std::function<verified_module(const sh_context*)>;
    explicit graph_adapter(lowering f, export_policy policy=export_policy::require_checked)
        :lower_(std::move(f)),policy_(policy) {
        if (!lower_) throw error("empty MLVM lowering service");
    }
    graph_adapter(const graph_adapter&)=delete;
    graph_adapter& operator=(const graph_adapter&)=delete;
    graph_adapter(graph_adapter&&)=delete;
    graph_adapter& operator=(graph_adapter&&)=delete;
    int install(sh_context* ctx) {
        if (!ctx) return 0;
        return sh_add_pass(ctx,SH_ADAPT,invoke,this);
    }
};
} // namespace shiba30::frontend_ir
