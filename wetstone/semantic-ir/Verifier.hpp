#pragma once
#include "Module.hpp"
#include "UseDef.hpp"
namespace wetstone::semantic {
struct VerificationError:std::invalid_argument {
    std::optional<Site> site;
    VerificationError(std::string message,std::optional<Site> at={}):
        std::invalid_argument(std::move(message)),site(at){}
};
inline bool terminates(ir::Opcode op){
    using O=ir::Opcode;return op==O::Return||op==O::Branch||op==O::Jump;
}
inline bool arithmetic(ir::Opcode op){
    using O=ir::Opcode;
    return op==O::Add||op==O::Sub||op==O::Mul||op==O::Div||op==O::Mod||op==O::Neg||op==O::Shl;
}
inline bool may_fault(ir::Opcode op){
    using O=ir::Opcode;
    return arithmetic(op)||op==O::Shr||op==O::Load||op==O::Store||op==O::Alloc||op==O::Free||op==O::Call;
}
inline bool comparison(ir::Opcode op){
    using O=ir::Opcode;return op==O::Eq||op==O::Ne||op==O::Lt||op==O::Le||op==O::Gt||op==O::Ge;
}
inline bool memory_operation(ir::Opcode op){
    using O=ir::Opcode;return op==O::Load||op==O::Store||op==O::Call||op==O::Alloc||op==O::Free;
}
inline bool valid_order(Ordering o){
    switch(o){case Ordering::None:case Ordering::Relaxed:case Ordering::Acquire:case Ordering::Consume:
    case Ordering::Release:case Ordering::AcqRel:case Ordering::SeqCst:return true;}return false;
}
inline bool valid_overflow(Overflow o){
    switch(o){case Overflow::Mathematical:case Overflow::Wrap:case Overflow::Trap:case Overflow::Undefined:return true;}return false;
}
inline void verify_signature(const Signature& s,const DataLayout& l){
    if(s.result.kind==Kind::Void)l.verify(s.result);else (void)l.layout(s.result);
    for(const auto& p:s.parameters){if(p.kind==Kind::Void)throw VerificationError("void parameter");(void)l.layout(p);}
}

// Strict executable-profile validation is deliberately separate from WIR1/2
// metadata validation, so old coarse adapters keep working without being
// incorrectly promoted to fully typed executions.
inline void verify_function(const Module& module,const DefinitionFunction& def){
    using O=ir::Opcode;
    const auto& f=def.function;const auto& sig=def.signature;
    verify_signature(sig,module.layout);
    if(sig.variadic)throw VerificationError("variadic definitions require explicit vararg IR operations");
    if(f.body.parameters.size()!=sig.parameters.size())throw VerificationError("parameter count differs from signature");
    for(const auto& [id,t]:f.types){
        if(t.kind==Kind::Void)throw VerificationError("SSA value cannot have void type");
        (void)module.layout.layout(t);
    }
    f.validate();
    for(std::size_t k=0;k<sig.parameters.size();++k)if(f.types.at(f.body.parameters[k])!=sig.parameters[k])
        throw VerificationError("parameter type differs from signature");
    auto cfg=ControlFlow(f);
    verify_point_ssa(f,cfg);
    std::set<unsigned> memory_definitions;
    for(const auto& b:f.body.blocks){
        if(b.instructions.empty()||!terminates(b.instructions.back().opcode))throw VerificationError("strict block must end in a terminator");
        for(std::size_t n=0;n<b.instructions.size();++n){
            Site site{b.id,n};const auto& i=b.instructions[n];auto op=i.opcode;
            auto require=[&](bool ok,const char* msg){if(!ok)throw VerificationError(msg,site);};
            require(!terminates(op)||n+1==b.instructions.size(),"terminator must be last");
            require(op==O::Branch||op==O::Jump||i.targets.empty(),"unexpected control targets");
            require(op==O::Phi||i.phi_predecessors.empty(),"unexpected phi predecessors");
            const auto* result=i.result?&f.types.at(*i.result):nullptr;
            const auto& args=i.arguments;
            auto arity=[&](std::size_t count,bool produces){require(args.size()==count&&bool(result)==produces,"incorrect instruction arity or result");};
            auto reference=[&](std::size_t k)->const Type* {
                if(k>=args.size()||args[k].is_constant)return nullptr;
                auto it=f.types.find(args[k].value);require(it!=f.types.end(),"unknown operand type");
                return &it->second;
            };
            auto operand=[&](std::size_t k,const Type& expected){
                require(k<args.size(),"missing operand");
                if(args[k].is_constant)require(immediate_fits(args[k].literal,expected),"immediate does not fit contextual integer type");
                else require(*reference(k)==expected,"operand type mismatch");
            };
            auto integer_result=[&](){require(result&&result->kind==Kind::Integer,"integer result required");};
            auto pointer_operand=[&](std::size_t k)->const Type&{
                auto p=reference(k);require(p&&p->kind==Kind::Pointer,"pointer SSA operand required");return *p;
            };
            auto offset=[&](std::size_t k){
                if(args[k].is_constant)require(args[k].literal>=0,"negative byte extent/offset");
                else{auto t=reference(k);require(t&&t->kind==Kind::Integer&&!t->signed_integer,"unsigned byte extent/offset required");}
            };
            auto condition=[&](){operand(0,boolean_type());};
            Metadata m;if(auto it=f.metadata.find(site);it!=f.metadata.end())m=it->second;
            require(valid_order(m.atomic)&&valid_overflow(m.overflow),"invalid metadata enum");
            require(m.overflow==Overflow::Mathematical||arithmetic(op)||op==O::Shr,"overflow policy on unsupported instruction");
            require(!m.exceptional_target||may_fault(op),"exception edge on non-faulting instruction");
            require((!m.memory_in&&!m.memory_out)||memory_operation(op),"memory token on non-memory instruction");
            require(!m.memory_out||(m.memory_in&&m.memory_in!=m.memory_out&&op!=O::Load&&memory_definitions.insert(*m.memory_out).second),"invalid memory definition token");
            if(m.atomic!=Ordering::None){
                require(op==O::Load||op==O::Store,"only atomic loads/stores are representable by this opcode set");
                require(op!=O::Load||(m.atomic!=Ordering::Release&&m.atomic!=Ordering::AcqRel),"invalid atomic load order");
                require(op!=O::Store||(m.atomic!=Ordering::Consume&&m.atomic!=Ordering::Acquire&&m.atomic!=Ordering::AcqRel),"invalid atomic store order");
            }
            switch(op){
            case O::Nop:arity(0,false);break;
            case O::Constant:arity(1,true);require(args[0].is_constant,"constant instruction requires immediate");operand(0,*result);break;
            case O::Copy:arity(1,true);operand(0,*result);break;
            case O::Input:arity(0,true);break;
            case O::Neg:arity(1,true);integer_result();operand(0,*result);break;
            case O::Add:case O::Sub:case O::Mul:case O::Div:case O::Mod:case O::BitAnd:case O::BitOr:case O::BitXor:
                arity(2,true);integer_result();operand(0,*result);operand(1,*result);break;
            case O::Shl:case O::Shr:
                arity(2,true);integer_result();operand(0,*result);
                if(!args[1].is_constant)require(reference(1)->kind==Kind::Integer,"integer shift count required");
                break;
            case O::Eq:case O::Ne:case O::Lt:case O::Le:case O::Gt:case O::Ge:{
                arity(2,true);require(is_boolean(*result),"comparison must produce u1");
                auto t=reference(0);if(!t)t=reference(1);
                require(t&&t->kind==Kind::Integer,"integer comparison requires a typed operand");
                operand(0,*t);operand(1,*t);break;
            }
            case O::Phi:
                require(result&&!args.empty(),"invalid phi result");
                for(std::size_t k=0;k<args.size();++k)operand(k,*result);
                break;
            case O::Alloc:
                require(result&&result->kind==Kind::Pointer&&args.size()==1,"allocation requires pointer result and byte size");
                offset(0);break;
            case O::AddressOf:{
                arity(0,true);require(result->kind==Kind::Pointer,"address-of must produce a pointer");
                auto g=module.globals.find(i.symbol);require(g!=module.globals.end(),"unknown global symbol");
                require(result->address_space==g->second.address_space&&(!pointee(*result)||*pointee(*result)==g->second.type),"global address type mismatch");
                break;
            }
            case O::Load:{
                require(result&&(args.size()==1||args.size()==2),"invalid load");
                const auto& p=pointer_operand(0);require(!pointee(p)||*pointee(p)==*result,"load pointee type mismatch");
                if(args.size()==2)offset(1);
                if(m.atomic!=Ordering::None)require(result->kind==Kind::Integer||result->kind==Kind::Pointer,"atomic load must have integer/pointer object type");
                break;
            }
            case O::Store:{
                require(!result&&(args.size()==2||args.size()==3),"invalid store");
                const auto& p=pointer_operand(0);auto t=pointee(p);if(!t)t=reference(1);
                require(t!=nullptr,"store through opaque pointer needs typed SSA value");
                operand(1,*t);if(args.size()==3)offset(2);
                if(m.atomic!=Ordering::None)require(t->kind==Kind::Integer||t->kind==Kind::Pointer,"atomic store must have integer/pointer object type");
                break;
            }
            case O::Free:arity(1,false);(void)pointer_operand(0);break;
            case O::Call:{
                auto s=module.signature(i.symbol);require(s!=nullptr,"unknown direct callee");
                require(args.size()>=s->parameters.size()&&(s->variadic||args.size()==s->parameters.size()),"call argument count mismatch");
                require(bool(result)==(s->result.kind!=Kind::Void),"call return presence mismatch");
                if(result)require(*result==s->result,"call result type mismatch");
                for(std::size_t k=0;k<s->parameters.size();++k)operand(k,s->parameters[k]);
                for(std::size_t k=s->parameters.size();k<args.size();++k)require(reference(k)!=nullptr,"variadic operand needs explicit type");
                break;
            }
            case O::Return:arity(sig.result.kind==Kind::Void?0:1,false);if(!args.empty())operand(0,sig.result);break;
            case O::Jump:arity(0,false);require(i.targets.size()==1,"invalid jump");break;
            case O::Branch:arity(1,false);condition();require(i.targets.size()==2,"invalid branch");break;
            case O::Assert:case O::Assume:arity(1,false);condition();break;
            case O::Sanitize:arity(1,true);operand(0,*result);break; // external semantic marker, not a pure identity
            default:throw VerificationError("unknown strict opcode",site);
            }
        }
    }
}
inline void verify_module(const Module& m){
    m.layout.validate();std::set<std::string> symbols;
    auto symbol=[&](const std::string& n){if(n.empty()||!symbols.insert(n).second)throw VerificationError("empty or duplicate module symbol");};
    auto linkage=[](Linkage l){if(l!=Linkage::Internal&&l!=Linkage::External)throw VerificationError("invalid linkage");};
    for(const auto& [name,g]:m.globals){
        symbol(name);linkage(g.linkage);(void)m.layout.pointer(g.address_space);
        auto l=m.layout.layout(g.type);
        switch(g.initializer){
        case Initializer::Declaration:
            if(g.linkage!=Linkage::External||!g.bytes.empty())throw VerificationError("invalid global declaration");
            break;
        case Initializer::ZeroFill:
            if(!g.bytes.empty())throw VerificationError("zero-fill global cannot contain bytes");
            break;
        case Initializer::Bytes:
            if(g.bytes.size()!=l.size)throw VerificationError("global initializer size mismatch");
            break;
        default:throw VerificationError("unknown global initializer kind");
        }
    }
    for(const auto& [name,ext]:m.externals){
        symbol(name);verify_signature(ext.signature,m.layout);
        if(ext.assumed_effects&&(ext.assumed_effects->bits&~EffectSet::valid_mask))throw VerificationError("unknown external effect bits");
    }
    for(const auto& [name,def]:m.functions){
        symbol(name);linkage(def.linkage);
        if(name!=def.function.body.name)throw VerificationError("function symbol/name mismatch");
        verify_signature(def.signature,m.layout);
    }
    for(const auto& [name,def]:m.functions)verify_function(m,def);
}
}
