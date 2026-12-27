#pragma once

// Language-neutral HIR and control-flow/SSA contracts. A language provider
// supplies lowering and declarations; Firestone independently checks graph
// structure, typed SSA and dominance. These products are not executable code.
#include <shiba30/frontend_ir.hpp>

namespace shiba30::frontend_ir {

namespace ir_detail {
inline void validate_effects(const std::vector<std::string>& effects) {
    if (effects.empty() || effects.size()>64)
        throw error("frontend IR requires explicit effects");
    std::set<std::string> seen;
    for (const auto& effect:effects)
        if (!qualified(effect) || !seen.insert(effect).second)
            throw error("invalid or duplicate frontend IR effect");
    if (seen.contains("pure") && seen.size()!=1)
        throw error("pure must be the sole frontend IR effect");
}
inline bool has_effect(const std::vector<std::string>& e, std::string_view name) {
    return std::find(e.begin(),e.end(),name)!=e.end();
}
} // namespace ir_detail

// An ordered HIR operation sequence. It is intentionally distinct from
// LibIR CFG/SSA and from MLVM: IDs are HIR operations, not native registers or
// MLVM value names. An operation may produce one typed result or no result.
struct hir_signature {
    std::string name;
    std::vector<std::string> operands;
    std::optional<std::string> result;
    std::vector<std::string> effects;
};
struct hir_operation {
    std::string name;
    std::vector<size_t> inputs;
    // Language-defined payload (e.g. literal spelling, field selector).
    // If it has meaning the provider's payload validator must check it.
    std::string payload;
    origin source;
};
struct hir_contract {
    hir_signature signature;
    std::function<bool(std::string_view)> validate_payload;
};
struct hir_record {
    hir_operation operation;
    hir_signature signature;
    provenance source;
};

class hir_artifact {
    source_snapshot source_;
    std::vector<hir_record> records_;
    hir_artifact(source_snapshot source,std::vector<hir_record> records)
        :source_(std::move(source)),records_(std::move(records)) {}
    friend hir_artifact verify_hir(source_snapshot,const std::vector<hir_contract>&,
                                   const std::vector<hir_operation>&,export_policy);
public:
    const source_snapshot& source() const noexcept {return source_;}
    const std::vector<hir_record>& records() const noexcept {return records_;}
    sh_semantic_state semantic_status() const noexcept {return source_.semantic_status();}
};

inline hir_artifact verify_hir(source_snapshot source,
                               const std::vector<hir_contract>& contracts,
                               const std::vector<hir_operation>& ops,
                               export_policy policy=export_policy::checked) {
    source.require(policy);
    if (contracts.size()>4096 || ops.size()>32768)
        throw error("frontend HIR size limit");
    std::map<std::string,const hir_contract*> index;
    for (const auto& c:contracts) {
        const auto& s=c.signature;
        ir_detail::validate_effects(s.effects);
        if (!ir_detail::qualified(s.name) || s.operands.size()>64 ||
            !std::all_of(s.operands.begin(),s.operands.end(),
                         [](auto const& t){return ir_detail::qualified(t);}) ||
            (s.result && !ir_detail::qualified(*s.result)) ||
            !index.emplace(s.name,&c).second)
            throw error("invalid or duplicate HIR signature");
    }
    std::vector<hir_record> out;
    out.reserve(ops.size());
    size_t bytes=0;
    for (const auto& op:ops) {
        auto it=index.find(op.name);
        if (it==index.end()) throw error("unknown HIR operation: "+op.name);
        const auto& c=*it->second;
        if (op.inputs.size()!=c.signature.operands.size())
            throw error("HIR operand arity mismatch");
        for (size_t i=0;i<op.inputs.size();++i) {
            if (op.inputs[i]>=out.size())
                throw error("HIR operand is not an earlier definition");
            const auto& ty=out[op.inputs[i]].signature.result;
            if (!ty || *ty!=c.signature.operands[i])
                throw error("HIR operand type mismatch");
        }
        if (op.payload.size()>(64u<<10) || op.payload.find('\0')!=op.payload.npos ||
            op.payload.size()>(8u<<20)-bytes)
            throw error("HIR payload size or encoding limit");
        bytes+=op.payload.size();
        if (c.validate_payload ? !c.validate_payload(op.payload) : !op.payload.empty())
            throw error("HIR payload rejected by declared contract");
        out.push_back({op,c.signature,source.resolve(op.source)});
    }
    return hir_artifact(std::move(source),std::move(out));
}

// Each CFG instruction, including parameters materialized by an instruction,
// branch/jump, phi and return, has one annotation. Entry parameters that are
// declared in SimpleSSAGraph::parameter() have no instruction and no row.
using instruction_position=std::pair<fir::BlockId,size_t>;
struct instruction_contract {
    origin source;
    std::vector<std::string> effects;
};
using cfg_contracts=std::map<instruction_position,instruction_contract>;
struct cfg_record {
    provenance source;
    std::vector<std::string> effects;
};
using cfg_records=std::map<instruction_position,cfg_record>;

namespace ir_detail {
inline cfg_records verify_cfg_metadata(const fir::ControlFlowGraph& cfg,
                                     const source_snapshot& source,
                                     const cfg_contracts& contracts) {
    if (cfg.blocks().empty() || cfg.blocks().size()>512 || contracts.size()>32768)
        throw error("frontend CFG size limit or missing entry");
    size_t count=0, operands=0;
    cfg_records out;
    for (auto block:cfg.blocks()) {
        const auto& body=cfg.block(block).instructions;
        if (body.size()>32768-count) throw error("frontend CFG instruction limit");
        count+=body.size();
        for (size_t i=0;i<body.size();++i) {
            const auto& ins=body[i];
            if (ins.operands.size()>131072-operands) throw error("frontend CFG operand limit");
            operands+=ins.operands.size();
            auto it=contracts.find({block,i});
            if (it==contracts.end()) throw error("missing CFG instruction annotation");
            const auto& e=it->second.effects;
            validate_effects(e);
            if (fir::is_terminator(ins.opcode) && !has_effect(e,"control"))
                throw error("CFG terminator requires control effect");
            if (ins.opcode==fir::Opcode::Store && !has_effect(e,"write"))
                throw error("CFG store requires write effect");
            if (ins.opcode==fir::Opcode::Load && !has_effect(e,"read"))
                throw error("CFG load requires read effect");
            out.emplace(it->first,cfg_record{source.resolve(it->second.source),e});
        }
    }
    if (contracts.size()!=count) throw error("extraneous CFG instruction annotation");
    return out;
}
inline void require_graph(const fir::Diagnostics& diagnostics) {
    if (!diagnostics.empty()) throw error("LibIR graph verification: "+diagnostics.front().message);
}
} // namespace ir_detail

// Immutable owning artifacts. In contrast to the full SSA verifier, CFG
// verification checks terminators, branches and instruction structure but not
// typed def-use/dominance; callers choose the contract they need.
class cfg_artifact {
    source_snapshot source_;
    fir::ControlFlowGraph graph_;
    cfg_records records_;
    cfg_artifact(source_snapshot s,fir::ControlFlowGraph g,cfg_records r)
        :source_(std::move(s)),graph_(std::move(g)),records_(std::move(r)) {}
    friend cfg_artifact verify_cfg(source_snapshot,fir::ControlFlowGraph,const cfg_contracts&,export_policy);
public:
    const fir::ControlFlowGraph& graph() const noexcept {return graph_;}
    const source_snapshot& source() const noexcept {return source_;}
    const cfg_records& records() const noexcept {return records_;}
    sh_semantic_state semantic_status() const noexcept {return source_.semantic_status();}
};

inline cfg_artifact verify_cfg(source_snapshot source,fir::ControlFlowGraph cfg,
                               const cfg_contracts& contracts,
                               export_policy policy=export_policy::checked) {
    source.require(policy);
    auto records=ir_detail::verify_cfg_metadata(cfg,source,contracts);
    ir_detail::require_graph(cfg.verify());
    return cfg_artifact(std::move(source),std::move(cfg),std::move(records));
}

class ssa_artifact {
    source_snapshot source_;
    fir::SimpleSSAGraph graph_;
    cfg_records records_;
    ssa_artifact(source_snapshot s,fir::SimpleSSAGraph g,cfg_records r)
        :source_(std::move(s)),graph_(std::move(g)),records_(std::move(r)) {}
    friend ssa_artifact verify_ssa(source_snapshot,fir::SimpleSSAGraph,const cfg_contracts&,export_policy);
public:
    const fir::SimpleSSAGraph& graph() const noexcept {return graph_;}
    const source_snapshot& source() const noexcept {return source_;}
    const cfg_records& records() const noexcept {return records_;}
    sh_semantic_state semantic_status() const noexcept {return source_.semantic_status();}
};

// Unlike MLVM's current flat text subset, this interface can represent
// control flow, phis and dominance using the actual Firestone LibIR verifier.
// No native machine code generation and no invented MLVM region syntax.
inline ssa_artifact verify_ssa(source_snapshot source,fir::SimpleSSAGraph ssa,
                               const cfg_contracts& contracts,
                               export_policy policy=export_policy::checked) {
    source.require(policy);
    if (ssa.value_count()>32768) throw error("frontend SSA value limit");
    auto records=ir_detail::verify_cfg_metadata(ssa.cfg(),source,contracts);
    ir_detail::require_graph(ssa.verify());
    return ssa_artifact(std::move(source),std::move(ssa),std::move(records));
}
} // namespace shiba30::frontend_ir
