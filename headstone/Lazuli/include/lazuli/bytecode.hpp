#ifndef LAZULI_BYTECODE_HPP
#define LAZULI_BYTECODE_HPP
#include "ast.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lazuli {

/// Bytecode is an owned, language-neutral data structure. It contains neither
/// executable pointers nor borrowed AST/source references.
enum class Op : unsigned char {
    Literal, Self, Local, Instance, ClassVar, Global, Constant,
    StoreLocal, StoreInstance, StoreClassVar, StoreGlobal, StoreConstant,
    Pop, Dup, DupN, DropBelow, Array, Hash, Range, Interpolate,
    Call, Setter, Yield, Super, Closure, Define, OpenClass, OpenModule,
    Loop, Try, Case, Jump, JumpFalse, JumpTrue, Return, Break, Next, Ret, JumpNil
};
enum class FunctionKind : unsigned char { Script, Method, Block, Lambda, Shared, ClassBody };
struct Instruction {
    Op op{};
    std::size_t arg{}, aux{};
    std::string text;
    Span span{};
    std::vector<std::size_t> splats; // positional argument indexes expanded at runtime
};
struct Function {
    FunctionKind kind{FunctionKind::Script};
    std::string name;
    std::vector<std::string> parameters, locals;
    std::vector<Instruction> code;
    std::map<std::string,std::size_t,std::less<>> defaults;
};
struct RescueClause {
    std::vector<std::size_t> classes;
    std::string binding;
    std::size_t body{};
};
struct TryPlan {
    std::size_t body{};
    std::vector<RescueClause> rescues;
    std::optional<std::size_t> otherwise, ensure;
};
struct CaseClause {
    std::vector<std::size_t> patterns;
    std::size_t body{};
};
struct CasePlan {
    bool subjectless{};
    std::vector<CaseClause> clauses;
    std::size_t otherwise{};
};
struct Program {
    std::vector<Function> functions;
    std::vector<TryPlan> tries;
    std::vector<CasePlan> cases;
    std::size_t entry{};
};
struct BytecodeError : std::runtime_error {
    Span span;
    explicit BytecodeError(std::string message, Span where={})
        :std::runtime_error(std::move(message)),span(where){}
};
struct BytecodeLimits {
    std::size_t functions=4096, instructions=262144, stack=8192, nesting=256;
};

inline std::string_view opcode_name(Op op) {
    switch(op) {
#define LAZ_OP(X) case Op::X: return #X
    LAZ_OP(Literal); LAZ_OP(Self); LAZ_OP(Local); LAZ_OP(Instance); LAZ_OP(ClassVar);
    LAZ_OP(Global); LAZ_OP(Constant); LAZ_OP(StoreLocal); LAZ_OP(StoreInstance);
    LAZ_OP(StoreClassVar); LAZ_OP(StoreGlobal); LAZ_OP(StoreConstant); LAZ_OP(Pop);
    LAZ_OP(Dup); LAZ_OP(DupN); LAZ_OP(DropBelow); LAZ_OP(Array); LAZ_OP(Hash);
    LAZ_OP(Range); LAZ_OP(Interpolate); LAZ_OP(Call); LAZ_OP(Setter); LAZ_OP(Yield);
    LAZ_OP(Super); LAZ_OP(Closure); LAZ_OP(Define); LAZ_OP(OpenClass); LAZ_OP(OpenModule);
    LAZ_OP(Loop); LAZ_OP(Try); LAZ_OP(Case); LAZ_OP(Jump); LAZ_OP(JumpFalse);
    LAZ_OP(JumpTrue); LAZ_OP(Return); LAZ_OP(Break); LAZ_OP(Next); LAZ_OP(Ret); LAZ_OP(JumpNil);
#undef LAZ_OP
    }
    return "?";
}
namespace bytecode_detail {
inline bool integer_literal(std::string_view text){
    if(text.empty())return false;
    if(text.front()=='-'||text.front()=='+')text.remove_prefix(1);
    unsigned base=10;
    if(text.size()>1&&text.front()=='0'){
        char p=text[1];
        if(p=='x'||p=='X'){base=16;text.remove_prefix(2);}
        else if(p=='b'||p=='B'){base=2;text.remove_prefix(2);}
        else if(p=='o'||p=='O'){base=8;text.remove_prefix(2);}
        else if(p=='d'||p=='D'){base=10;text.remove_prefix(2);}
        else base=8;
    }
    bool previous=false;
    for(char c:text){
        if(c=='_'){if(!previous)return false;previous=false;continue;}
        unsigned d=c>='0'&&c<='9'?static_cast<unsigned>(c-'0'):
          c>='a'&&c<='z'?static_cast<unsigned>(c-'a'+10):
          c>='A'&&c<='Z'?static_cast<unsigned>(c-'A'+10):36;
        if(d>=base)return false;previous=true;
    }
    return previous;
}
inline bool legal_literal(Kind k) {
    return k==Kind::Nil || k==Kind::Bool || k==Kind::Integer || k==Kind::Float ||
           k==Kind::String || k==Kind::Symbol || k==Kind::Regex;
}
inline void fail(const Node& n, std::string message) { throw BytecodeError(std::move(message),n.span); }
inline void count(const Node& n,std::size_t size) {
    if(n.children.size()!=size)fail(n,"malformed AST node arity");
}
inline bool scoped(Kind k) {
    return k==Kind::Def || k==Kind::Lambda || k==Kind::BlockLiteral ||
        k==Kind::Class || k==Kind::Module;
}
inline void collect_locals(const Node& n,std::set<std::string>& out,std::size_t depth=0) {
    if(depth>256)fail(n,"AST nesting limit exceeded");
    if(scoped(n.kind))return;
    if(n.kind==Kind::Assign && n.children.size()==2 && n.children[0].kind==Kind::Var)
        out.insert(n.children[0].text);
    if(n.kind==Kind::Rescue && !n.names.empty())out.insert(n.names[0]);
    for(auto& child:n.children)collect_locals(child,out,depth+1);
}
class Compiler {
    Program program_;
    BytecodeLimits limits_;
    std::size_t count_{};
    std::size_t depth_{};
    static Op load_kind(Kind k) {
        switch(k){
        case Kind::Var:return Op::Local;case Kind::Ivar:return Op::Instance;
        case Kind::Cvar:return Op::ClassVar;case Kind::Gvar:return Op::Global;
        case Kind::Constant:return Op::Constant;
        default:throw BytecodeError("not a variable");
        }
    }
    static Op store_kind(Kind k) {
        switch(k){
        case Kind::Var:return Op::StoreLocal;case Kind::Ivar:return Op::StoreInstance;
        case Kind::Cvar:return Op::StoreClassVar;case Kind::Gvar:return Op::StoreGlobal;
        case Kind::Constant:return Op::StoreConstant;
        default:throw BytecodeError("not an assignable variable");
        }
    }
    std::size_t emit(std::size_t fn,const Node& n,Op op,std::size_t arg=0,std::size_t aux=0,std::string text={}) {
        if(++count_>limits_.instructions)fail(n,"bytecode instruction limit exceeded");
        auto& code=program_.functions[fn].code;
        auto at=code.size();code.push_back({op,arg,aux,std::move(text),n.span,{}});return at;
    }
    void patch(std::size_t fn,std::size_t at) {
        program_.functions[fn].code.at(at).arg=program_.functions[fn].code.size();
    }
    void nil(std::size_t fn,const Node& n){emit(fn,n,Op::Literal,static_cast<std::size_t>(Kind::Nil));}
    std::size_t jump_if_nil(std::size_t fn,const Node& n){
        // Preserve the receiver as the result on the short-circuit path.
        emit(fn,n,Op::Dup);
        return emit(fn,n,Op::JumpNil);
    }
    std::size_t function(const Node& node,FunctionKind kind,std::string name,std::vector<std::string> params={},
                         std::vector<Node> defaults={}) {
        if(program_.functions.size()>=limits_.functions)fail(node,"bytecode function count limit exceeded");
        if(params.size()>limits_.stack)fail(node,"parameter limit exceeded");
        auto id=program_.functions.size();
        std::set<std::string> locals; collect_locals(node,locals);
        for(auto& param:params){
            auto plain=param;
            if(plain.starts_with("*")||plain.starts_with("&"))plain.erase(0,1);
            if(!plain.empty())locals.insert(plain);
        }
        std::vector<std::string> lv(locals.begin(),locals.end());
        program_.functions.push_back({kind,std::move(name),std::move(params),std::move(lv),{}, {}});
        for(auto& d:defaults){
            if(d.kind!=Kind::Assign||d.children.size()!=2||d.children[0].kind!=Kind::Var)
                fail(d,"malformed default parameter");
            auto param=d.children[0].text;
            auto actual=function(d.children[1],FunctionKind::Shared,"<parameter-default>");
            if(!program_.functions[id].defaults.emplace(std::move(param),actual).second)
                fail(d,"duplicate default parameter");
        }
        expression(id,node);
        emit(id,node,Op::Ret);
        return id;
    }
    std::vector<std::size_t> arguments(std::size_t fn,const std::vector<Node>& nodes,std::size_t begin,std::size_t end){
        std::vector<std::size_t> splats;
        for(std::size_t i=begin;i<end;++i){
            if(nodes[i].kind==Kind::Splat){
                count(nodes[i],1);if(nodes[i].text=="&")fail(nodes[i],"block must be final call argument");expression(fn,nodes[i].children[0]);splats.push_back(i-begin);
            }else expression(fn,nodes[i]);
        }
        return splats;
    }
    void emit_args(std::size_t fn,const Node& n,Op op,std::size_t argc,std::size_t aux,std::string text,std::vector<std::size_t> splats){
        auto at=emit(fn,n,op,argc,aux,std::move(text));
        program_.functions[fn].code[at].splats=std::move(splats);
    }
    void call(std::size_t fn,const Node& n) {
        if(n.children.empty())fail(n,"call without receiver");
        bool implicit=n.children[0].kind==Kind::Implicit;
        if(implicit&&n.kind==Kind::SafeCall)fail(n,"safe call requires an explicit receiver");
        if(implicit)emit(fn,n,Op::Self);else expression(fn,n.children[0]);
        std::optional<std::size_t> skip;
        if(n.kind==Kind::SafeCall)skip=jump_if_nil(fn,n);
        bool forwarded=n.children.size()>1&&n.children.back().kind==Kind::Splat&&n.children.back().text=="&";
        bool block=forwarded||(n.children.size()>1&&n.children.back().kind==Kind::BlockLiteral);
        auto argc=n.children.size()-1-static_cast<std::size_t>(block);
        auto splats=arguments(fn,n.children,1,1+argc);
        if(forwarded){count(n.children.back(),1);expression(fn,n.children.back().children[0]);}
        else if(block)expression(fn,n.children.back());
        emit_args(fn,n,Op::Call,argc,(block?1u:0u)|(implicit?2u:0u)|(forwarded?4u:0u),n.text,std::move(splats));
        if(skip)patch(fn,*skip);
    }
    void sequence(std::size_t fn,const Node& n) {
        if(n.children.empty()){nil(fn,n);return;}
        for(std::size_t i=0;i<n.children.size();++i){
            expression(fn,n.children[i]);
            if(i+1<n.children.size())emit(fn,n,Op::Pop);
        }
    }
    void assign(std::size_t fn,const Node& n) {
        count(n,2);auto& lhs=n.children[0];auto& rhs=n.children[1];
        const std::string op=n.text.empty()?"=":n.text;
        const bool logical=op=="||="||op=="&&=";
        const bool simple=op=="=";
        auto finish_compound=[&](){
            expression(fn,rhs);
            if(!simple&&!logical){
                if(op.size()<2||op.back()!='=')fail(n,"invalid compound assignment");
                emit(fn,n,Op::Call,1,0,op.substr(0,op.size()-1));
            }
        };
        if(lhs.kind==Kind::Var||lhs.kind==Kind::Ivar||lhs.kind==Kind::Cvar||
           lhs.kind==Kind::Gvar||lhs.kind==Kind::Constant){
            if(!simple)emit(fn,lhs,load_kind(lhs.kind),0,0,lhs.text);
            if(logical){
                emit(fn,n,Op::Dup);
                auto branch=emit(fn,n,op=="||="?Op::JumpTrue:Op::JumpFalse);
                emit(fn,n,Op::Pop);expression(fn,rhs);
                emit(fn,lhs,store_kind(lhs.kind),0,0,lhs.text);
                patch(fn,branch);
            } else {
                finish_compound();
                emit(fn,lhs,store_kind(lhs.kind),0,0,lhs.text);
            }
            return;
        }
        if(lhs.kind!=Kind::Index&&lhs.kind!=Kind::Call&&lhs.kind!=Kind::SafeCall)
            fail(lhs,"invalid assignment target");
        if(lhs.children.empty())fail(lhs,"assignment target lacks receiver");
        if(lhs.kind!=Kind::Index&&lhs.children.size()!=1)fail(lhs,"attribute assignment cannot have call arguments");
        expression(fn,lhs.children[0]);
        std::optional<std::size_t> skip;
        if(lhs.kind==Kind::SafeCall)skip=jump_if_nil(fn,lhs);
        auto splats=arguments(fn,lhs.children,1,lhs.children.size());
        auto group=lhs.children.size();auto argc=group-1;
        std::string get=lhs.kind==Kind::Index?"[]":lhs.text;
        auto set=get+"=";
        if(!simple){
            emit(fn,n,Op::DupN,group);
            emit_args(fn,lhs,Op::Call,argc,0,get,splats);
        }
        if(logical){
            emit(fn,n,Op::Dup);
            auto branch=emit(fn,n,op=="||="?Op::JumpTrue:Op::JumpFalse);
            emit(fn,n,Op::Pop);expression(fn,rhs);
            emit_args(fn,lhs,Op::Setter,argc,0,set,splats);
            auto end=emit(fn,n,Op::Jump);
            patch(fn,branch);
            emit(fn,n,Op::DropBelow,group);
            patch(fn,end);
        } else {
            finish_compound();emit_args(fn,lhs,Op::Setter,argc,0,set,splats);
        }
        if(skip)patch(fn,*skip);
    }
    void try_expr(std::size_t fn,const Node& n) {
        if(n.children.empty())fail(n,"empty begin expression");
        TryPlan plan;
        plan.body=function(n.children[0],FunctionKind::Shared,"<begin>");
        for(std::size_t i=1;i<n.children.size();++i){
            const auto& c=n.children[i];
            if(c.kind==Kind::Rescue){
                if(c.children.empty())fail(c,"missing rescue body");
                RescueClause clause;
                for(std::size_t j=0;j+1<c.children.size();++j)
                    clause.classes.push_back(function(c.children[j],FunctionKind::Shared,"<rescue-class>"));
                if(c.names.size()>1)fail(c,"multiple rescue bindings");
                if(!c.names.empty())clause.binding=c.names[0];
                clause.body=function(c.children.back(),FunctionKind::Shared,"<rescue>");
                plan.rescues.push_back(std::move(clause));
            }else if(c.kind==Kind::Ensure){
                count(c,1);if(plan.ensure)fail(c,"duplicate ensure");
                plan.ensure=function(c.children[0],FunctionKind::Shared,"<ensure>");
            }else if(c.kind==Kind::Block&&!plan.otherwise)
                plan.otherwise=function(c,FunctionKind::Shared,"<else>");
            else fail(c,"invalid begin clause");
        }
        auto id=program_.tries.size();program_.tries.push_back(std::move(plan));emit(fn,n,Op::Try,id);
    }
    void case_expr(std::size_t fn,const Node& n) {
        if(n.children.size()<2)fail(n,"case has no clauses");
        CasePlan plan;plan.subjectless=n.text=="subjectless";
        expression(fn,n.children.front());
        for(std::size_t i=1;i+1<n.children.size();++i){
            auto& clause=n.children[i];if(clause.kind!=Kind::When||clause.children.size()<2)fail(clause,"malformed when");
            CaseClause item;
            for(std::size_t j=0;j+1<clause.children.size();++j)
                item.patterns.push_back(function(clause.children[j],FunctionKind::Shared,"<when-pattern>"));
            item.body=function(clause.children.back(),FunctionKind::Shared,"<when>");
            plan.clauses.push_back(std::move(item));
        }
        plan.otherwise=function(n.children.back(),FunctionKind::Shared,"<case-else>");
        auto id=program_.cases.size();program_.cases.push_back(std::move(plan));emit(fn,n,Op::Case,id);
    }
    void expression(std::size_t fn,const Node& n) {
        if(++depth_>limits_.nesting)fail(n,"compiler nesting limit exceeded");
        struct Guard{std::size_t& depth;~Guard(){--depth;}}guard{depth_};
        if(legal_literal(n.kind)){
            std::string data=n.text;
            if(n.kind==Kind::Regex&&!n.names.empty())data+='\0',data+=n.names[0];
            emit(fn,n,Op::Literal,static_cast<std::size_t>(n.kind),0,std::move(data));return;
        }
        switch(n.kind){
        case Kind::Program:case Kind::Block:sequence(fn,n);return;
        case Kind::Self:case Kind::Implicit:emit(fn,n,Op::Self);return;
        case Kind::Var:case Kind::Constant:case Kind::Ivar:case Kind::Cvar:case Kind::Gvar:
            emit(fn,n,load_kind(n.kind),0,n.kind==Kind::Var&&!n.names.empty()&&n.names[0]=="unbound"?1u:0u,n.text);return;
        case Kind::Assign:assign(fn,n);return;
        case Kind::Array:{
            auto splats=arguments(fn,n.children,0,n.children.size());
            emit_args(fn,n,Op::Array,n.children.size(),0,"",std::move(splats));return;}
        case Kind::Hash:{
            std::vector<std::size_t> splats;
            for(std::size_t j=0;j<n.children.size();++j){
                auto& c=n.children[j];
                if(c.kind==Kind::Splat&&c.text=="**"){count(c,1);expression(fn,c.children[0]);splats.push_back(j);continue;}
                if(c.kind!=Kind::Pair)fail(c,"hash requires key-value pairs");count(c,2);expression(fn,c.children[0]);expression(fn,c.children[1]);
            }
            emit_args(fn,n,Op::Hash,n.children.size(),0,"",std::move(splats));return;}
        case Kind::Range:
            count(n,2);expression(fn,n.children[0]);expression(fn,n.children[1]);emit(fn,n,Op::Range,n.text=="...");return;
        case Kind::Interpolated:
            for(auto& c:n.children)expression(fn,c);
            emit(fn,n,Op::Interpolate,n.children.size());return;
        case Kind::Call:case Kind::SafeCall:call(fn,n);return;
        case Kind::Index:{
            if(n.children.empty())fail(n,"missing index receiver");
            expression(fn,n.children[0]);auto splats=arguments(fn,n.children,1,n.children.size());
            emit_args(fn,n,Op::Call,n.children.size()-1,0,"[]",std::move(splats));return;}
        case Kind::Unary:
            count(n,1);expression(fn,n.children[0]);emit(fn,n,Op::Call,0,0,n.text=="+"?"+@":n.text=="-"?"-@":n.text=="not"?"!":n.text);return;
        case Kind::Binary:case Kind::Logical:
            count(n,2);expression(fn,n.children[0]);
            if(n.text=="&&"||n.text=="||"||n.text=="and"||n.text=="or"){
                emit(fn,n,Op::Dup);
                auto branch=emit(fn,n,n.text=="&&"||n.text=="and"?Op::JumpFalse:Op::JumpTrue);
                emit(fn,n,Op::Pop);expression(fn,n.children[1]);patch(fn,branch);
            }else{expression(fn,n.children[1]);emit(fn,n,Op::Call,1,0,n.text);}
            return;
        case Kind::If:{
            if(n.children.size()<2||n.children.size()>3)fail(n,"malformed if expression");
            expression(fn,n.children[0]);auto branch=emit(fn,n,Op::JumpFalse);
            expression(fn,n.children[1]);auto end=emit(fn,n,Op::Jump);
            patch(fn,branch);if(n.children.size()==3)expression(fn,n.children[2]);else nil(fn,n);
            patch(fn,end);return;}
        case Kind::While:case Kind::Until:{
            count(n,2);auto cond=function(n.children[0],FunctionKind::Shared,"<loop-condition>");
            auto body=function(n.children[1],FunctionKind::Shared,"<loop-body>");
            emit(fn,n,Op::Loop,cond,body,n.kind==Kind::Until?"until":"while");return;}
        case Kind::Def:{
            if(n.children.empty())fail(n,"missing method body");
            std::vector<Node> defaults(n.children.begin(),n.children.end()-1);
            emit(fn,n,Op::Define,function(n.children.back(),FunctionKind::Method,n.text,n.names,std::move(defaults)),0,n.text);return;}
        case Kind::Class:
            count(n,2);expression(fn,n.children[0]);emit(fn,n,Op::OpenClass,function(n.children[1],FunctionKind::ClassBody,n.text),0,n.text);return;
        case Kind::Module:
            count(n,1);emit(fn,n,Op::OpenModule,function(n.children[0],FunctionKind::ClassBody,n.text),0,n.text);return;
        case Kind::Lambda:case Kind::BlockLiteral:{
            if(n.children.empty())fail(n,"missing block body");
            std::vector<Node> defaults(n.children.begin(),n.children.end()-1);
            emit(fn,n,Op::Closure,function(n.children.back(),n.kind==Kind::Lambda?FunctionKind::Lambda:FunctionKind::Block,"<block>",n.names,std::move(defaults)));return;}
        case Kind::Yield:{
            auto splats=arguments(fn,n.children,0,n.children.size());
            emit_args(fn,n,Op::Yield,n.children.size(),0,"",std::move(splats));return;}
        case Kind::Super:{
            bool forwarded=!n.children.empty()&&n.children.back().kind==Kind::Splat&&n.children.back().text=="&";
            auto argc=n.children.size()-static_cast<std::size_t>(forwarded);
            auto splats=arguments(fn,n.children,0,argc);
            if(forwarded){count(n.children.back(),1);expression(fn,n.children.back().children[0]);}
            emit_args(fn,n,Op::Super,argc,(n.text=="forward"?1u:0u)|(forwarded?2u:0u),"",std::move(splats));return;}
        case Kind::Return:case Kind::Break:case Kind::Next:
            if(n.children.size()>1)fail(n,"multiple return values not implemented");
            if(n.children.empty())nil(fn,n);else expression(fn,n.children[0]);
            emit(fn,n,n.kind==Kind::Return?Op::Return:n.kind==Kind::Break?Op::Break:Op::Next);return;
        case Kind::Begin:try_expr(fn,n);return;
        case Kind::Case:case_expr(fn,n);return;
        default:fail(n,"unsupported AST construct in bytecode compiler");
        }
    }
public:
    explicit Compiler(BytecodeLimits limits):limits_(limits){}
    Program run(const Node& n){
        program_.entry=function(n,FunctionKind::Script,"<main>");
        return std::move(program_);
    }
};
}

/// Verification is mandatory before execution of externally supplied bytecode.
/// A worklist solves the exact stack height of every reachable instruction;
/// joins at mismatched heights, underflows and invalid references fail closed.
inline void verify(const Program& p,BytecodeLimits limits={}) {
    auto reject=[](std::string message,Span s={}){throw BytecodeError("invalid bytecode: "+std::move(message),s);};
    if(p.functions.empty()||p.functions.size()>limits.functions||p.entry>=p.functions.size()||
       p.functions[p.entry].kind!=FunctionKind::Script)reject("entry function");
    if(p.tries.size()>limits.instructions||p.cases.size()>limits.instructions)reject("metadata size");
    auto function=[&](std::size_t id,FunctionKind kind,Span where={}) {
        if(id>=p.functions.size()||p.functions[id].kind!=kind)reject("function reference",where);
    };
    for(auto& t:p.tries){
        function(t.body,FunctionKind::Shared);
        if(t.ensure)function(*t.ensure,FunctionKind::Shared);
        if(t.otherwise)function(*t.otherwise,FunctionKind::Shared);
        if(t.rescues.size()>limits.instructions)reject("rescue size");
        for(auto& r:t.rescues){
            if(r.classes.size()>limits.instructions)reject("rescue classes size");
            for(auto id:r.classes)function(id,FunctionKind::Shared);
            function(r.body,FunctionKind::Shared);
        }
    }
    for(auto& c:p.cases){
        function(c.otherwise,FunctionKind::Shared);
        if(c.clauses.size()>limits.instructions)reject("case size");
        for(auto& w:c.clauses){
            if(w.patterns.empty()||w.patterns.size()>limits.instructions)reject("when pattern count");
            for(auto id:w.patterns)function(id,FunctionKind::Shared);
            function(w.body,FunctionKind::Shared);
        }
    }
    std::size_t instructions{};
    for(auto& f:p.functions) {
        if(static_cast<unsigned>(f.kind)>static_cast<unsigned>(FunctionKind::ClassBody)||
           f.code.empty()||f.code.size()>limits.instructions-instructions||
           f.parameters.size()>limits.stack||f.locals.size()>limits.instructions)reject("function size");
        instructions+=f.code.size();
        std::set<std::string> params;bool rest=false,block=false;
        for(auto name:f.parameters){
            bool is_rest=name.starts_with("*"),is_block=name.starts_with("&");
            if(block)reject("parameter after block argument");
            if(is_rest){if(rest)reject("duplicate rest parameter");rest=true;}
            if(is_block)block=true;
            if(is_rest||is_block)name.erase(0,1);
            if(name.empty()||!params.insert(name).second)reject("duplicate/empty parameter");
            if((is_rest||is_block)&&f.defaults.count(name))reject("default for rest/block parameter");
        }
        for(auto& [name,id]:f.defaults){
            if(!params.count(name))reject("default for unknown parameter");
            function(id,FunctionKind::Shared);
        }
        std::set<std::string> loc;
        for(auto& name:f.locals)if(name.empty()||!loc.insert(name).second)reject("duplicate/empty local");
        struct Effect{std::size_t need{},put{};bool terminal{};};
        auto effect=[&](const Instruction& i)->Effect {
            if(i.arg>limits.stack){
                switch(i.op){
                case Op::Array:case Op::Hash:case Op::Interpolate:case Op::Call:
                case Op::Setter:case Op::Yield:case Op::Super:case Op::DupN:
                case Op::DropBelow:reject("operand exceeds stack limit",i.span);break;
                default:break;
                }
            }
            switch(i.op){
            case Op::Literal:
                if(i.arg>static_cast<std::size_t>(Kind::Splat)||!bytecode_detail::legal_literal(static_cast<Kind>(i.arg)))reject("literal kind",i.span);
                if(static_cast<Kind>(i.arg)==Kind::Bool&&i.text!="true"&&i.text!="false")reject("Boolean literal",i.span);
                if(static_cast<Kind>(i.arg)==Kind::Integer&&!bytecode_detail::integer_literal(i.text))reject("Integer literal",i.span);
                if(static_cast<Kind>(i.arg)==Kind::Float){
                    auto text=i.text;std::erase(text,'_');double value{};
                    auto result=std::from_chars(text.data(),text.data()+text.size(),value,std::chars_format::general);
                    if(result.ec!=std::errc{}||result.ptr!=text.data()+text.size())reject("Float literal",i.span);
                }
                return {0,1};
            case Op::Self:return {0,1};
            case Op::Local:case Op::Instance:case Op::Global:case Op::ClassVar:case Op::Constant:
                if(i.text.empty()||i.aux>(i.op==Op::Local?1u:0u))reject("invalid variable",i.span);
                return {0,1};
            case Op::StoreLocal:case Op::StoreInstance:case Op::StoreClassVar:case Op::StoreGlobal:case Op::StoreConstant:
                if(i.text.empty())reject("empty variable",i.span);
                return {1,1};
            case Op::Pop:return {1,0};
            case Op::Dup:return {1,2};
            case Op::DupN:if(!i.arg||i.arg>limits.stack/2)reject("dup operand",i.span);return {i.arg,i.arg*2};
            case Op::DropBelow:if(i.arg>=limits.stack)reject("drop operand",i.span);return {i.arg+1,1};
            case Op::Array:case Op::Interpolate:return {i.arg,1};
            case Op::Hash:if(i.arg>limits.stack/2||i.splats.size()>i.arg)reject("hash operand",i.span);return {i.arg*2-i.splats.size(),1};
            case Op::Range:if(i.arg>1)reject("range operand",i.span);return {2,1};
            case Op::Call:
                if(i.aux>7||((i.aux&4u)&&!(i.aux&1u))||i.text.empty()||i.arg>=limits.stack)reject("call operand",i.span);
                return {i.arg+1+(i.aux&1u),1};
            case Op::Setter:
                if(i.text.empty()||i.arg>=limits.stack)reject("setter operand",i.span);
                return {i.arg+2,1};
            case Op::Yield:return {i.arg,1};
            case Op::Super:
                if(i.aux>3||((i.aux&1u)&&i.arg))reject("super operand",i.span);
                return {i.arg+((i.aux&2u)?1u:0u),1};
            case Op::Closure:
                if(i.arg>=p.functions.size()||(p.functions[i.arg].kind!=FunctionKind::Block&&p.functions[i.arg].kind!=FunctionKind::Lambda))reject("closure function",i.span);
                return {0,1};
            case Op::Define:if(i.text.empty())reject("empty method name",i.span);function(i.arg,FunctionKind::Method,i.span);return {0,1};
            case Op::OpenClass:case Op::OpenModule:
                if(i.text.empty())reject("empty class/module name",i.span);
                function(i.arg,FunctionKind::ClassBody,i.span);return {i.op==Op::OpenClass?1u:0u,1};
            case Op::Loop:function(i.arg,FunctionKind::Shared,i.span);function(i.aux,FunctionKind::Shared,i.span);
                if(i.text!="while"&&i.text!="until")reject("loop kind",i.span);
                return {0,1};
            case Op::Try:if(i.arg>=p.tries.size())reject("try reference",i.span);return {0,1};
            case Op::Case:if(i.arg>=p.cases.size())reject("case reference",i.span);return {1,1};
            case Op::Jump:case Op::JumpFalse:case Op::JumpTrue:case Op::JumpNil:
                if(i.arg>=f.code.size())reject("jump target",i.span);
                return {i.op==Op::Jump?0u:1u,0};
            case Op::Return:case Op::Break:case Op::Next:case Op::Ret:return {1,0,true};
            default:reject("unknown opcode",i.span);return {};
            }
        };
        // Validate even unreachable code before control-flow traversal.
        std::vector<Effect> effects;effects.reserve(f.code.size());
        for(auto& i:f.code){
            if(!i.splats.empty()){
                if(i.op!=Op::Array&&i.op!=Op::Hash&&i.op!=Op::Call&&i.op!=Op::Setter&&i.op!=Op::Yield&&i.op!=Op::Super)reject("unexpected splat metadata",i.span);
                std::size_t previous{};bool first=true;
                for(auto at:i.splats){if(at>=i.arg||(!first&&at<=previous))reject("invalid splat index",i.span);previous=at;first=false;}
            }
            effects.push_back(effect(i));
        }
        const auto unknown=std::numeric_limits<std::size_t>::max();
        std::vector<std::size_t> heights(f.code.size(),unknown);heights[0]=0;
        std::deque<std::size_t> queue{0};
        auto visit=[&](std::size_t pc,std::size_t height,Span span){
            if(pc>=f.code.size())reject("fallthrough outside function",span);
            if(heights[pc]==unknown){heights[pc]=height;queue.push_back(pc);}
            else if(heights[pc]!=height)reject("incompatible stack heights at join",span);
        };
        while(!queue.empty()){
            auto pc=queue.front();queue.pop_front();auto& i=f.code[pc];auto e=effects[pc];auto h=heights[pc];
            if(h<e.need)reject("stack underflow",i.span);
            if(i.op==Op::Ret&&h!=1)reject("function result stack is not singleton",i.span);
            const auto base=h-e.need;
            if(e.put>limits.stack||base>limits.stack-e.put)reject("stack bound",i.span);
            auto out=base+e.put;
            if(e.terminal)continue;
            if(i.op==Op::Jump){visit(i.arg,out,i.span);continue;}
            if(i.op==Op::JumpTrue||i.op==Op::JumpFalse||i.op==Op::JumpNil)visit(i.arg,out,i.span);
            visit(pc+1,out,i.span);
        }
    }
}
inline Program compile(const Node& ast,BytecodeLimits limits={}) {
    auto p=bytecode_detail::Compiler(limits).run(ast);
    verify(p,limits);
    return p;
}
inline std::string disassemble(const Program& p) {
    std::ostringstream out;
    for(std::size_t id=0;id<p.functions.size();++id){
        auto& f=p.functions[id];out<<"function "<<id<<" "<<f.name<<"(";
        for(std::size_t j=0;j<f.parameters.size();++j){if(j)out<<", ";out<<f.parameters[j];}
        out<<")\n";
        for(std::size_t pc=0;pc<f.code.size();++pc){
            const auto& i=f.code[pc];
            out<<"  "<<pc<<"  "<<opcode_name(i.op)<<" "<<i.arg<<" "<<i.aux;
            if(!i.text.empty())out<<"  "<<i.text;
            out<<"  @"<<i.span.begin<<":"<<i.span.end<<"\n";
        }
    }
    return out.str();
}
}

#endif // LAZULI_BYTECODE_HPP
