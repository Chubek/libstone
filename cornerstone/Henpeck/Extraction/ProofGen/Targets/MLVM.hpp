#pragma once
#include "../IR.hpp"
#include "../../../Algorithms/Synthesis/X86Backend.hpp"
#ifdef HENPECK_PROOFGEN_WITH_MLVM
#include <MLVM/ilkern/ilkern.h>
#endif

namespace Henpeck::proofgen {
namespace word_target {
namespace p=Firestone::proof;
namespace x86=henpeck::algorithms::synthesis::general::x86;

struct WordFunction {
    std::vector<p::Term> formals;
    p::Term body;
};
using Env=std::map<std::string,p::Term>;
class Lower {
    const Program& program_;
    Budget budget_;
    p::Term checked(p::Term t) {
        budget_.depth(t.depth());
        bounded(t.key().size()<=budget_.limits().bytes,"word target term limit");
        return t;
    }
    p::Term lower(const Expr& e,const Env& env,std::size_t depth) {
        budget_.tick();budget_.depth(depth);
        require(e.type==bv64_type(),"word target supports BV64 only");
        switch(e.op) {
        case Op::Number:return checked(p::Term::number(literal(e.text,e.type,budget_.limits()),x86::word()));
        case Op::Var:return env.at(e.text);
        case Op::Let:{
            auto value=lower(e.kids[0],env,depth+1);
            auto inner=env;inner.insert_or_assign(e.text,std::move(value));
            return lower(e.kids[1],inner,depth+1);
        }
        case Op::Call:{
            const auto& f=function(program_,e.text);
            Env inner;
            for(std::size_t i=0;i<f.params.size();++i)
                inner.emplace(f.params[i].name,lower(e.kids[i],env,depth+1));
            return lower(f.body,inner,depth+1);
        }
        case Op::Prim:{
            auto a=lower(e.kids[0],env,depth+1);
            if(e.text=="neg")return checked(p::unary(p::Op::Neg,a));
            if(e.text=="bitnot")return checked(p::unary(p::Op::BvNot,a));
            require(e.kids.size()==2,"unsupported word target primitive");
            auto b=lower(e.kids[1],env,depth+1);
            static const std::map<std::string,p::Op> ops={
                {"add",p::Op::Add},{"sub",p::Op::Sub},{"mul",p::Op::Mul},
                {"bitand",p::Op::BvAnd},{"bitor",p::Op::BvOr},{"xor",p::Op::BvXor},
                {"shl",p::Op::BvShl},{"shr",p::Op::BvLShr}};
            auto it=ops.find(e.text);require(it!=ops.end(),"unsupported word target primitive");
            // Do not assume the machine's masked count matches source semantics.
            if(it->second==p::Op::BvShl||it->second==p::Op::BvLShr)
                require(b.op()==p::Op::Number&&Integer(b.symbol())<Integer(64),
                        "word target shift requires literal count 0..63");
            return checked(p::binary(it->second,a,b));
        }
        default:throw Error("unsupported word target expression");
        }
    }
public:
    Lower(const Program& program,Limits limits):program_(program),budget_(limits){}
    WordFunction run() {
        verify(program_,budget_.limits());
        const auto& f=entry(program_);
        require(f.result==bv64_type(),"word target requires BV64 result");
        Env env;std::vector<p::Term> formals;
        for(std::size_t i=0;i<f.params.size();++i) {
            require(f.params[i].type==bv64_type(),"word target requires BV64 parameters");
            // Generated names avoid source-name collisions or target-language injection.
            auto t=p::Term::free("a"+std::to_string(i),x86::word());
            env.emplace(f.params[i].name,t);formals.push_back(t);
        }
        return {std::move(formals),lower(f.body,env,0)};
    }
};
struct Instruction {
    std::string op, result;
    std::vector<std::string> operands;
    std::optional<std::int64_t> immediate;
};
struct Module {
    std::size_t arity;
    std::vector<Instruction> instructions;
    std::string result;
};
class SSA {
    Budget budget_;
    Module module_;
    std::map<p::Term,std::string> emitted_;
    std::string append(Instruction ins) {
        bounded(module_.instructions.size()<budget_.limits().nodes,"MLVM instruction limit");
        auto result="v"+std::to_string(module_.instructions.size());
        ins.result=result;module_.instructions.push_back(std::move(ins));
        return result;
    }
    std::string value(const p::Term& t) {
        budget_.tick();budget_.depth(t.depth());
        if(t.op()==p::Op::Free)return t.symbol();
        auto prior=emitted_.find(t);if(prior!=emitted_.end())return prior->second;
        Instruction ins{};
        if(t.op()==p::Op::Number) {
            Integer n(t.symbol());
            if(n>=(Integer(1)<<63))n=n-(Integer(1)<<64);
            ins.op="const";ins.immediate=n.to_int64();
        } else {
            static const std::map<p::Op,std::string> names={
                {p::Op::Add,"add"},{p::Op::Sub,"sub"},{p::Op::Mul,"mul"},
                {p::Op::Neg,"neg"},{p::Op::BvNot,"not"},
                {p::Op::BvAnd,"and"},{p::Op::BvOr,"or"},{p::Op::BvXor,"xor"},
                {p::Op::BvShl,"shl"},{p::Op::BvLShr,"shr"}};
            auto pos=names.find(t.op());require(pos!=names.end(),"unsupported MLVM operator");
            ins.op=pos->second;
            for(const auto& a:t.args())ins.operands.push_back(value(a));
        }
        auto result=append(std::move(ins));
        // MLVM's optimization kernel folds "shr" as arithmetic right shift.
        // A mask makes logical BV64 semantics independent of sign extension.
        if(t.op()==p::Op::BvLShr) {
            auto count=static_cast<unsigned>(Integer(t.args()[1].symbol()).to_int64());
            if(count!=0) {
                auto mask=p::Term::number((Integer(1)<<(64-count))-Integer(1),x86::word());
                auto m=value(mask);
                result=append(Instruction{"and","",{result,m},{}});
            }
        }
        emitted_.emplace(t,result);return result;
    }
public:
    SSA(const WordFunction& f,Limits limits):budget_(limits),module_{f.formals.size(),{},""}{
        module_.result=value(f.body);
    }
    Module take(){return std::move(module_);}
};
inline std::string json(const Module& m,Limits l) {
    std::string out="{\"schema\":\"proofgen.word/1\",\"functions\":[{\"name\":\"proofgen_entry\",\"entry\":\"entry\",\"return_type\":\"i64\",\"params\":[";
    auto append=[&](const std::string& s){
        bounded(s.size()<=l.bytes&&out.size()<=l.bytes-s.size(),"MLVM output limit");out+=s;
    };
    for(std::size_t i=0;i<m.arity;++i) {
        if(i)append(",");
        append("{\"name\":\"a"+std::to_string(i)+"\",\"type\":\"i64\"}");
    }
    append("],\"blocks\":[{\"name\":\"entry\",\"successors\":[],\"instructions\":[");
    for(std::size_t i=0;i<m.instructions.size();++i) {
        const auto& ins=m.instructions[i];if(i)append(",");
        append("{\"op\":\""+ins.op+"\",\"result\":\""+ins.result+"\",\"type\":\"i64\",\"operands\":[");
        for(std::size_t j=0;j<ins.operands.size();++j){if(j)append(",");append("\""+ins.operands[j]+"\"");}
        append("]");if(ins.immediate)append(",\"value\":"+std::to_string(*ins.immediate));append("}");
    }
    append("],\"terminator\":{\"op\":\"ret\",\"value\":\""+m.result+"\",\"type\":\"i64\"}}]}]}\n");
    return out;
}
#ifdef HENPECK_PROOFGEN_WITH_MLVM
struct TreeDelete {void operator()(mlvm_k_value* v)const noexcept {mlvm_k_free(v);}};
using Tree=std::unique_ptr<mlvm_k_value,TreeDelete>;
inline Tree tree(mlvm_k_value* v){if(!v)throw std::bad_alloc();return Tree(v);}
inline Tree object(){return tree(mlvm_k_new(MLVM_K_OBJECT));}
inline Tree array(){return tree(mlvm_k_new(MLVM_K_ARRAY));}
inline Tree str(const std::string& s){return tree(mlvm_k_string(s.c_str()));}
inline void put(Tree& t,const char* k,Tree v){if(!mlvm_k_put(t.get(),k,v.release()))throw std::bad_alloc();}
inline void push(Tree& t,Tree v){if(!mlvm_k_push(t.get(),v.release()))throw std::bad_alloc();}
inline void linked_verify(const Module& m) {
    auto root=object(), funcs=array(), f=object(), params=array(), blocks=array(), block=object(), instructions=array();
    put(f,"name",str("proofgen_entry"));put(f,"entry",str("entry"));put(f,"return_type",str("i64"));
    for(std::size_t i=0;i<m.arity;++i){auto p=object();put(p,"name",str("a"+std::to_string(i)));put(p,"type",str("i64"));push(params,std::move(p));}
    put(f,"params",std::move(params));put(block,"name",str("entry"));put(block,"successors",array());
    for(const auto& i:m.instructions) {
        auto ins=object(),operands=array();
        put(ins,"op",str(i.op));put(ins,"type",str("i64"));put(ins,"result",str(i.result));
        for(const auto& arg:i.operands)push(operands,str(arg));
        put(ins,"operands",std::move(operands));
        if(i.immediate)put(ins,"value",tree(mlvm_k_integer(*i.immediate)));
        push(instructions,std::move(ins));
    }
    put(block,"instructions",std::move(instructions));auto term=object();
    put(term,"op",str("ret"));put(term,"value",str(m.result));put(term,"type",str("i64"));
    put(block,"terminator",std::move(term));push(blocks,std::move(block));
    put(f,"blocks",std::move(blocks));push(funcs,std::move(f));put(root,"functions",std::move(funcs));
    auto options=object();put(options,"operation",str("verify_module"));
    auto response=tree(mlvm_ilkern_run("ilkern.verify.ir_verifier",root.get(),options.get()));
    auto result=mlvm_k_get(response.get(),"result");
    auto status=mlvm_k_get(result,"status");
    auto valid=mlvm_k_get(mlvm_k_get(result,"value"),"valid");
    require(status&&status->kind==MLVM_K_STRING&&std::string(status->as.string)=="ok"&&
            valid&&valid->kind==MLVM_K_BOOL&&valid->as.boolean,"MLVM ILKERN rejected module");
}
#endif
}
inline bool mlvm_linked_verifier_available() noexcept {
#ifdef HENPECK_PROOFGEN_WITH_MLVM
    return true;
#else
    return false;
#endif
}
inline std::string emit_mlvm(const Program& program,Limits limits={}) {
    auto word=word_target::Lower(program,limits).run();
    auto module=word_target::SSA(word,limits).take();
#ifdef HENPECK_PROOFGEN_WITH_MLVM
    word_target::linked_verify(module);
#endif
    return word_target::json(module,limits);
}
inline bool replay_mlvm(const Program& program,const std::string& ir,Limits limits={}) {
    try{return ir.size()<=limits.bytes&&ir==emit_mlvm(program,limits);}
    catch(const std::exception&){return false;}
}
struct NativeArtifact {std::string code,evidence;};
inline NativeArtifact emit_native(const Program& program,Limits limits={}) {
    namespace p=Firestone::proof;
    namespace x86=word_target::x86;
    auto word=word_target::Lower(program,limits).run();
    p::Theory theory;
    auto art=x86::compile(theory,word.body,word.formals,{},limits);
    require(x86::verify_bytes(theory,word.body,word.formals,art,{},limits).status==Status::Checked,
            "native machine equality replay failed");
    return {std::string(art.code.begin(),art.code.end()),x86::serialize(art,limits)};
}
inline bool replay_native(const Program& program,const NativeArtifact& native,Limits limits={}) {
    namespace p=Firestone::proof;
    namespace x86=word_target::x86;
    try {
        auto word=word_target::Lower(program,limits).run();
        bounded(native.code.size()<=limits.bytes,"machine code limit");
        auto artifact=x86::deserialize(native.evidence,limits);
        if(native.code!=std::string(artifact.code.begin(),artifact.code.end()))return false;
        if(native.evidence!=x86::serialize(artifact,limits))return false;
        p::Theory theory;
        return x86::verify_bytes(theory,word.body,word.formals,artifact,{},limits).status==Status::Checked;
    } catch(const std::exception&) {return false;}
}
}
