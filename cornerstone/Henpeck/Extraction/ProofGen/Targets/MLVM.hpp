#pragma once
#include "../IR.hpp"
#include "../../../Algorithms/Synthesis/X86Backend.hpp"
#include <charconv>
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
inline constexpr std::string_view module_head=
    "{\"schema\":\"proofgen.word/1\",\"functions\":[{\"name\":\"proofgen_entry\",\"entry\":\"entry\",\"return_type\":\"i64\",\"params\":[";
inline constexpr std::string_view block_head=
    "],\"blocks\":[{\"name\":\"entry\",\"successors\":[],\"instructions\":[";
inline constexpr std::string_view return_head="],\"terminator\":{\"op\":\"ret\",\"value\":";
inline constexpr std::string_view module_tail=",\"type\":\"i64\"}}]}]}\n";
inline std::string json(const Module& m,Limits l) {
    std::string out;
    auto append=[&](std::string_view s){
        bounded(s.size()<=l.bytes&&out.size()<=l.bytes-s.size(),"MLVM output limit");out+=s;
    };
    append(module_head);
    for(std::size_t i=0;i<m.arity;++i) {
        if(i)append(",");
        append("{\"name\":\"a"+std::to_string(i)+"\",\"type\":\"i64\"}");
    }
    append(block_head);
    for(std::size_t i=0;i<m.instructions.size();++i) {
        const auto& ins=m.instructions[i];if(i)append(",");
        append("{\"op\":\""+ins.op+"\",\"result\":\""+ins.result+"\",\"type\":\"i64\",\"operands\":[");
        for(std::size_t j=0;j<ins.operands.size();++j){if(j)append(",");append("\""+ins.operands[j]+"\"");}
        append("]");if(ins.immediate)append(",\"value\":"+std::to_string(*ins.immediate));append("}");
    }
    append(return_head);append("\""+m.result+"\"");append(module_tail);
    return out;
}

// Read the actual ProofGen word-profile JSON. This deliberately is not a
// general JSON or ILKERN parser: the envelope and field order are fixed.
class WordJson {
    std::string_view rest_;
    Budget budget_;
    bool take(std::string_view text) {
        if(rest_.substr(0,text.size())!=text)return false;
        rest_.remove_prefix(text.size());return true;
    }
    void expect(std::string_view text){require(take(text),"invalid ProofGen MLVM JSON");}
    std::string ident() {
        expect("\"");
        auto end=rest_.find('"');
        require(end>0&&end<=32,"invalid MLVM identifier length");
        auto text=rest_.substr(0,end);
        for(char c:text)require((c>='a'&&c<='z')||(c>='0'&&c<='9'),"invalid MLVM identifier");
        rest_.remove_prefix(end+1);
        return std::string(text);
    }
    std::int64_t immediate() {
        std::int64_t value=0;
        auto first=rest_.data();
        auto result=std::from_chars(first,first+rest_.size(),value);
        require(result.ec==std::errc{},"invalid MLVM i64 immediate");
        auto digits=static_cast<std::size_t>(result.ptr-first);
        require(rest_.substr(0,digits)==std::to_string(value),"noncanonical MLVM i64 immediate");
        rest_.remove_prefix(digits);
        return value;
    }
public:
    WordJson(std::string_view text,Limits limits):rest_(text),budget_(limits) {
        bounded(text.size()<=limits.bytes,"MLVM input limit");
    }
    Module parse() {
        Module m{};
        expect(module_head);
        if(!take(block_head)) {
            do {
                budget_.tick();
                bounded(m.arity<budget_.limits().nodes,"MLVM parameter limit");
                expect("{\"name\":");
                require(ident()=="a"+std::to_string(m.arity++),"invalid MLVM parameter");
                expect(",\"type\":\"i64\"}");
            } while(take(","));
            expect(block_head);
        }
        if(!take(return_head)) {
            do {
                budget_.tick();
                bounded(m.instructions.size()<budget_.limits().nodes,"MLVM instruction limit");
                Instruction i;
                expect("{\"op\":");i.op=ident();
                expect(",\"result\":");i.result=ident();
                expect(",\"type\":\"i64\",\"operands\":[");
                if(!take("]")) {
                    do {
                        require(i.operands.size()<2,"too many MLVM operands");
                        i.operands.push_back(ident());
                    } while(take(","));
                    expect("]");
                }
                if(take(",\"value\":"))i.immediate=immediate();
                expect("}");m.instructions.push_back(std::move(i));
            } while(take(","));
            expect(return_head);
        }
        m.result=ident();expect(module_tail);
        require(rest_.empty(),"trailing MLVM input");
        return m;
    }
};

inline p::Term decode(const Module& m,const WordFunction& source,Limits limits) {
    struct Definition {
        p::Term value;
        // A right shift may sign extend. Until masked, its logical model
        // cannot be used as an ordinary BV64 value.
        unsigned unmasked_shift=0;
    };
    require(m.arity==source.formals.size(),"MLVM entry arity mismatch");
    Budget budget(limits);
    std::map<std::string,Definition> values;
    for(const auto& param:source.formals) {
        budget.tick();values.emplace(param.symbol(),Definition{param});
    }
    auto get=[&](const std::string& name)->const Definition& {
        auto it=values.find(name);
        require(it!=values.end(),"undefined MLVM operand");
        return it->second;
    };
    auto plain=[&](const std::string& name)->const p::Term& {
        const auto& def=get(name);
        require(!def.unmasked_shift,"unmasked MLVM right shift");
        return def.value;
    };
    auto model=[&](const Instruction& i)->Definition {
        if(i.op=="const") {
            require(i.immediate&&i.operands.empty(),"invalid MLVM const");
            auto n=Integer(*i.immediate);
            if(n<Integer(0))n=n+(Integer(1)<<64);
            return {p::Term::number(n,x86::word())};
        }
        require(!i.immediate,"unexpected MLVM immediate");
        if(i.op=="neg"||i.op=="not") {
            require(i.operands.size()==1,"invalid MLVM unary arity");
            return {p::unary(i.op=="neg"?p::Op::Neg:p::Op::BvNot,plain(i.operands[0]))};
        }
        require(i.operands.size()==2,"invalid MLVM binary arity");
        const auto& left=get(i.operands[0]);
        const auto& right=plain(i.operands[1]);
        if(left.unmasked_shift) {
            const auto mask=(Integer(1)<<(64-left.unmasked_shift))-Integer(1);
            require(i.op=="and"&&right.op()==p::Op::Number&&Integer(right.symbol())==mask,
                    "invalid MLVM logical shift mask");
            return {left.value};
        }
        if(i.op=="shl"||i.op=="shr") {
            require(right.op()==p::Op::Number&&Integer(right.symbol())<Integer(64),"invalid MLVM shift count");
            if(i.op=="shl")return {p::binary(p::Op::BvShl,left.value,right)};
            return {p::binary(p::Op::BvLShr,left.value,right),
                    static_cast<unsigned>(Integer(right.symbol()).to_int64())};
        }
        static const std::map<std::string,p::Op> ops={
            {"add",p::Op::Add},{"sub",p::Op::Sub},{"mul",p::Op::Mul},
            {"and",p::Op::BvAnd},{"or",p::Op::BvOr},{"xor",p::Op::BvXor}};
        auto op=ops.find(i.op);
        require(op!=ops.end(),"unknown word-profile MLVM opcode");
        return {p::binary(op->second,left.value,right)};
    };
    for(const auto& ins:m.instructions) {
        budget.tick();
        auto def=model(ins);
        budget.depth(def.value.depth());
        bounded(def.value.key().size()<=limits.bytes,"MLVM decoded term limit");
        require(values.emplace(ins.result,std::move(def)).second,"duplicate MLVM definition");
    }
    return plain(m.result);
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
inline Tree linked_input(const Module& m) {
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
    put(root,"schema",str("proofgen.word/1"));
    return root;
}
inline void linked_verify(const Module& m) {
    auto root=linked_input(m);
    auto options=object();put(options,"operation",str("verify_module"));
    auto response=tree(mlvm_ilkern_run("ilkern.verify.ir_verifier",root.get(),options.get()));
    auto result=mlvm_k_get(response.get(),"result");
    auto status=mlvm_k_get(result,"status");
    auto valid=mlvm_k_get(mlvm_k_get(result,"value"),"valid");
    require(status&&status->kind==MLVM_K_STRING&&std::string(status->as.string)=="ok"&&
            valid&&valid->kind==MLVM_K_BOOL&&valid->as.boolean,"MLVM ILKERN rejected module");
}
#endif
inline void validate_json(std::string_view text,const WordFunction& source,Limits limits) {
    const auto module=WordJson(text,limits).parse();
    require(decode(module,source,limits)==source.body,"MLVM translation mismatch");
    require(json(module,limits)==text,"noncanonical MLVM JSON");
#ifdef HENPECK_PROOFGEN_WITH_MLVM
    linked_verify(module);
#endif
}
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
    auto text=word_target::json(module,limits);
    word_target::validate_json(text,word,limits);
    return text;
}
inline bool replay_mlvm(const Program& program,const std::string& ir,Limits limits={}) {
    try {
        bounded(ir.size()<=limits.bytes,"MLVM input limit");
        const auto source=word_target::Lower(program,limits).run();
        auto canonical=word_target::SSA(source,limits).take();
        if(ir!=word_target::json(canonical,limits))return false;
        word_target::validate_json(ir,source,limits);
        return true;
    }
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
