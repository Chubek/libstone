#pragma once
#include "Verified.hpp"

namespace Henpeck::proofgen {
inline std::string serialize_verified(const VerifiedArtifact& a,const VerifiedLimits& l={}){
    verified_detail::certificate_shape(a,l);
    wire_detail::Writer w("HPV1;",l.ir);
    w.field(serialize(a.input,l.ir));w.field(serialize(a.output,l.ir));
    w.count(a.passes.size());
    for(const auto& p:a.passes){
        w.count(static_cast<std::size_t>(p.kind));w.count(p.parent);w.count(p.begin);w.count(p.end);
    }
    w.count(a.steps.size());
    for(const auto& s:a.steps){
        w.count(s.function);w.count(static_cast<std::size_t>(s.rule));w.count(s.path.size());
        for(auto i:s.path){
            bounded(i<l.ir.nodes,"certificate path index limit");
            w.count(i);
        }
    }
    return w.take();
}
inline VerifiedArtifact deserialize_verified(std::string_view bytes,const VerifiedLimits& l={}){
    wire_detail::Reader r(bytes,"HPV1;",l.ir);
    VerifiedArtifact a;
    a.input=Henpeck::proofgen::deserialize(r.field(),l.ir);a.output=Henpeck::proofgen::deserialize(r.field(),l.ir);
    auto n=r.count(l.max_passes);
    for(std::size_t i=0;i<n;++i){
        PassRecord p;p.kind=static_cast<PassKind>(r.count(static_cast<std::size_t>(PassKind::Inline)));
        p.parent=r.count(i);p.begin=r.count(l.max_rewrites);p.end=r.count(l.max_rewrites);a.passes.push_back(p);
    }
    n=r.count(l.max_rewrites);
    for(std::size_t i=0;i<n;++i){
        RewriteStep s;s.function=r.count(a.input.functions.size()-1);
        s.rule=static_cast<RewriteRule>(r.count(static_cast<std::size_t>(RewriteRule::BooleanConditional)));
        auto depth=r.count(std::min(l.ir.depth,std::size_t{512}));
        for(std::size_t j=0;j<depth;++j)s.path.push_back(r.count(l.ir.nodes-1));
        a.steps.push_back(std::move(s));
    }
    r.end();
    verified_detail::certificate_shape(a,l);
    return a;
}

inline std::string serialize_ssa(const SSAGraph& graph,Limits l){
    wire_detail::Writer w("HPSSA1;",l);
    bounded(!graph.blocks.empty()&&graph.blocks.size()<=l.nodes,"SSA wire block limit");
    w.count(graph.blocks.size());
    auto remaining=l.nodes;
    auto value=[&](std::size_t id,Ty type){
        bounded(id<l.nodes&&remaining>0,"SSA wire value limit");
        --remaining;
        require(ssa_detail::scalar(Type{type}),"SSA wire value type");
        w.count(id);w.count(static_cast<std::size_t>(type));
    };
    for(const auto& b:graph.blocks){
        bounded(b.params.size()<=remaining,"SSA wire parameter limit");
        w.count(b.params.size());
        for(auto p:b.params)value(p.id,p.type);
        bounded(b.instructions.size()<=remaining,"SSA wire instruction limit");
        w.count(b.instructions.size());
        for(const auto& ins:b.instructions){
            value(ins.result,ins.type);
            require(ssa_detail::instruction(ins.op)&&ins.operands.size()<=2,"SSA wire instruction shape");
            w.count(static_cast<std::size_t>(ins.op));w.field(ins.text);w.count(ins.operands.size());
            for(auto operand:ins.operands){bounded(operand<l.nodes,"SSA wire operand limit");w.count(operand);}
        }
        require(b.exit.kind>=SSAExitKind::Return&&b.exit.kind<=SSAExitKind::Branch&&
                b.exit.targets.size()==static_cast<std::size_t>(b.exit.kind),"SSA wire terminator shape");
        bounded(b.exit.value<l.nodes,"SSA wire exit value limit");
        w.count(static_cast<std::size_t>(b.exit.kind));w.count(b.exit.value);
        for(auto target:b.exit.targets){
            require(target<graph.blocks.size(),"SSA wire exit target out of range");
            w.count(target);
        }
    }
    return w.take();
}
inline SSAGraph deserialize_ssa(std::string_view bytes,Limits l={}){
    wire_detail::Reader r(bytes,"HPSSA1;",l);
    auto blocks=r.count(l.nodes);
    require(blocks>0,"SSA wire has no entry block");
    auto remaining=l.nodes;
    SSAGraph g;
    for(std::size_t i=0;i<blocks;++i){
        SSABlock b;
        auto params=r.count(remaining);remaining-=params;
        for(std::size_t j=0;j<params;++j)
            b.params.push_back({r.count(l.nodes-1),static_cast<Ty>(r.count(static_cast<std::size_t>(Ty::BV64)))});
        auto instructions=r.count(remaining);remaining-=instructions;
        for(std::size_t j=0;j<instructions;++j){
            SSAInstruction ins;
            ins.result=r.count(l.nodes-1);ins.type=static_cast<Ty>(r.count(static_cast<std::size_t>(Ty::BV64)));
            ins.op=static_cast<Op>(r.count(static_cast<std::size_t>(Op::Prim)));
            require(ssa_detail::instruction(ins.op),"SSA wire instruction opcode");
            ins.text=r.field();
            auto n=r.count(2);
            for(std::size_t k=0;k<n;++k)ins.operands.push_back(r.count(l.nodes-1));
            b.instructions.push_back(std::move(ins));
        }
        auto kind=r.count(static_cast<std::size_t>(SSAExitKind::Branch));
        b.exit.kind=static_cast<SSAExitKind>(kind);b.exit.value=r.count(l.nodes-1);
        for(std::size_t j=0;j<kind;++j)b.exit.targets.push_back(r.count(blocks-1));
        g.blocks.push_back(std::move(b));
    }
    r.end();
    return g;
}
}
