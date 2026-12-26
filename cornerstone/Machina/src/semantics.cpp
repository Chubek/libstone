#include "internal.hpp"
#include <algorithm>
#include <set>
#include <sstream>
namespace machina {
namespace {
using detail::Reader;using detail::ensure;
bool boolean_literal(const std::string& name){
    return name=="true"||name=="false";
}
std::string binding_name(Reader& r){
    auto name=r.ident();
    ensure(!boolean_literal(name),"reserved binding name "+name);
    return name;
}
int precedence(const std::string& s){
    if(s=="||")return 1;
    if(s=="&&")return 2;
    if(s=="|")return 3;
    if(s=="^")return 4;
    if(s=="&")return 5;
    if(s=="=="||s=="!=")return 6;
    if(s=="<"||s==">"||s=="<="||s==">=")return 7;
    if(s=="<<"||s==">>")return 8;
    if(s=="+"||s=="-")return 9;
    if(s=="*"||s=="/"||s=="%")return 10;
    return 0;
}
Expr expr(Reader&,int=1);
Expr primary(Reader& r){
    if(r.eat("(")){auto e=expr(r);r.need(")");return e;}
    if(r.at("-")||r.at("!")||r.at("~")){
        Expr e{Expr::Unary,0,r.tokens[r.pos++].text,{},0};
        e.args.push_back(primary(r));
        return e;
    }
    if(r.cur().kind==Token::Number)return {Expr::Constant,r.num(),"",{},0};
    auto name=r.ident();
    if(boolean_literal(name))return {Expr::Constant,name=="true"?Word{1}:Word{0},"",{},0};
    if(r.eat("(")){
        Expr e{Expr::Call,0,name,{},0};
        if(!r.eat(")")){do{e.args.push_back(expr(r));}while(r.eat(","));r.need(")");}return e;
    }return {Expr::Variable,0,name,{},0};
}
Expr expr(Reader& r,int min){
    auto e=primary(r);
    while(r.cur().kind==Token::Symbol&&precedence(r.cur().text)>=min){
        auto op=r.tokens[r.pos++].text;auto rhs=expr(r,precedence(op)+1);
        Expr binary{Expr::Binary,0,std::move(op),{},0};
        binary.args.reserve(2);
        binary.args.push_back(std::move(e));
        binary.args.push_back(std::move(rhs));
        e=std::move(binary);
    }return e;
}
std::vector<Statement> block(Reader& r){
    std::vector<Statement> out;r.need("{");
    while(!r.eat("}")){
        if(r.end())r.error("unterminated transition block");
        auto key=r.ident();Statement s{};
        if(key=="let"){s.kind=Statement::Let;s.name=binding_name(r);r.need("=");s.args.push_back(expr(r));}
        else if(key=="if"){
            s.kind=Statement::If;r.need("(");s.args.push_back(expr(r));r.need(")");s.yes=block(r);
            if(r.eat("else"))s.no=block(r);
            out.push_back(std::move(s));continue;
        }else if(key=="next"||key=="trap"){s.kind=key=="next"?Statement::Next:Statement::Trap;}
        else {
            static const std::unordered_map<std::string,std::pair<Statement::Kind,std::size_t>> ops={
                {"push",{Statement::Push,1}},{"store",{Statement::Store,2}},{"write",{Statement::Write,2}},
                {"require",{Statement::Require,1}},{"jump",{Statement::Jump,1}},{"halt",{Statement::Halt,1}}};
            auto it=ops.find(key);if(it==ops.end())r.error("unknown statement "+key);
            s.kind=it->second.first;r.need("(");
            for(std::size_t i=0;i<it->second.second;++i){if(i)r.need(",");s.args.push_back(expr(r));}r.need(")");
        }r.need(";");out.push_back(std::move(s));
    }return out;
}
using Env=std::unordered_map<std::string,std::size_t>;
struct Validator {
    Instruction& ins;std::size_t next_id{};
    void available(std::int64_t depth,std::int64_t n){ensure(depth+static_cast<std::int64_t>(ins.take)>=n,"stack underflow in transition "+ins.name);}
    void expression(Expr& e,const Env& env,std::int64_t& d){
        for(auto& a:e.args)expression(a,env,d);
        if(e.kind==Expr::Variable){auto it=env.find(e.text);ensure(it!=env.end(),"undefined variable "+e.text+" in "+ins.name);e.id=it->second;}
        if(e.kind==Expr::Call){
            static const std::unordered_map<std::string,std::size_t> arity={{"pop",0},{"peek",0},{"load",1},{"read",1},{"pc",0},{"depth",0},{"steps",0}};
            auto it=arity.find(e.text);ensure(it!=arity.end()&&it->second==e.args.size(),"unknown call or wrong arity: "+e.text);
            if(e.text=="pop"){available(d,1);--d;}else if(e.text=="peek")available(d,1);
        }
    }
    void complete(std::int64_t d){ensure(d==static_cast<std::int64_t>(ins.give)-static_cast<std::int64_t>(ins.take),"declared stack effect disagrees with transition "+ins.name);}
    // Each branch must leave the same depth when it rejoins. All paths must terminate.
    bool statements(std::vector<Statement>& b,Env env,std::int64_t& d){
        bool live=true;
        for(auto& s:b){
            ensure(live,"unreachable transition statement in "+ins.name);
            for(auto& e:s.args)expression(e,env,d);
            switch(s.kind){
                case Statement::Let:ensure(!env.count(s.name),"duplicate local "+s.name);s.id=next_id++;env[s.name]=s.id;break;
                case Statement::Push:++d;if(d>0)ins.peak=std::max(ins.peak,static_cast<std::size_t>(d));break;
                case Statement::If:{
                    auto a=d,c=d;bool l=statements(s.yes,env,a),r=statements(s.no,env,c);
                    if(l&&r)ensure(a==c,"inconsistent stack depth at join in "+ins.name);
                    if(l)d=a;else if(r)d=c;live=l||r;break;}
                case Statement::Next:complete(d);ins.falls=true;live=false;break;
                case Statement::Jump:{
                    auto& e=s.args[0];
                    ensure(e.kind==Expr::Variable&&e.id<ins.operands.size()&&ins.operands[e.id].kind==OperandKind::Target,"jump requires a target operand");
                    ins.targets.push_back(e.id);complete(d);live=false;break;}
                case Statement::Halt:complete(d);ins.halts=true;live=false;break;
                case Statement::Trap:ins.traps=true;live=false;break;
                default:break;
            }
        }return live;
    }
    void validate(){
        Env env;for(auto& o:ins.operands)ensure(env.emplace(o.name,next_id++).second,"duplicate operand "+o.name);
        std::int64_t d=0;ensure(!statements(ins.body,env,d),"transition has path without next/jump/halt/trap: "+ins.name);
        ins.locals=next_id;std::sort(ins.targets.begin(),ins.targets.end());ins.targets.erase(std::unique(ins.targets.begin(),ins.targets.end()),ins.targets.end());
    }
};
}
Machine Machine::parse(const std::string& src){
    Reader r(src);Machine m;r.need("machine");m.name=r.ident();r.need("{");std::set<std::string> seen;
    while(!r.eat("}")){
        if(r.end())r.error("unterminated machine");
        auto key=r.ident();
        if(key=="instruction"){
            Instruction ins;ins.name=r.ident();ensure(seen.insert("ins:"+ins.name).second,"duplicate instruction "+ins.name);r.need("(");
            if(!r.eat(")")){do{
                Operand a;a.name=binding_name(r);r.need(":");auto kind=r.ident();
                if(kind=="i64"||kind=="imm")a.kind=OperandKind::Immediate;else if(kind=="target")a.kind=OperandKind::Target;else if(kind=="slot")a.kind=OperandKind::Slot;else r.error("unknown operand type "+kind);
                ins.operands.push_back(a);
            }while(r.eat(","));r.need(")");}
            r.need("stack");ins.take=r.count();r.need("->");ins.give=r.count();
            ins.body=block(r);Validator{ins}.validate();m.instructions.push_back(std::move(ins));
        }else{
            ensure(seen.insert(key).second,"duplicate machine option "+key);r.need("=");auto v=r.num();r.need(";");
            if(key=="fuel")m.fuel=v;
            else {ensure(v<=1000000,"machine capacity limit exceeded");if(key=="stack")m.stack_cap=v;else if(key=="slots")m.slots_cap=v;else if(key=="memory")m.memory_cap=v;else r.error("unknown machine option "+key);}
        }
    }
    ensure(r.end(),"trailing machine input");ensure(!m.instructions.empty(),"machine has no instructions");ensure(m.instructions.size()<=65536,"too many instructions");
    for(auto& ins:m.instructions)ensure(ins.take<=m.stack_cap&&ins.give<=m.stack_cap,"instruction stack effect exceeds capacity");
    return m;
}
std::size_t Machine::opcode(const std::string& name)const{
    for(std::size_t i=0;i<instructions.size();++i)if(instructions[i].name==name)return i;
    throw Diagnostic("unknown opcode "+name);
}
std::uint64_t Machine::fingerprint()const{
    Word h=14695981039346656037ull;
    auto num=[&](Word n){for(unsigned i=0;i<8;i++){h^=n&255;h*=1099511628211ull;n>>=8;}};
    auto str=[&](const std::string& s){num(s.size());for(unsigned char c:s){h^=c;h*=1099511628211ull;}};
    std::function<void(const Expr&)> e=[&](const Expr& x){num(x.kind);num(x.value);str(x.text);num(x.args.size());for(auto& a:x.args)e(a);};
    std::function<void(const std::vector<Statement>&)> b=[&](const auto& xs){num(xs.size());for(auto& x:xs){num(x.kind);str(x.name);num(x.args.size());for(auto&a:x.args)e(a);b(x.yes);b(x.no);}};
    str(name);num(stack_cap);num(slots_cap);num(memory_cap);num(instructions.size());
    for(auto& i:instructions){str(i.name);num(i.take);num(i.give);num(i.operands.size());for(auto& a:i.operands){str(a.name);num(static_cast<Word>(a.kind));}b(i.body);}
    return h;
}
}
