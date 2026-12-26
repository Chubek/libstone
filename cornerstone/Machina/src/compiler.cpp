#include "internal.hpp"
#include <algorithm>
#include <cctype>
#include <deque>
#include <fstream>
#include <locale>
#include <optional>
#include <set>
#include <sstream>
namespace machina {
namespace {
using detail::Reader;using detail::ensure;
constexpr std::size_t max_program_size=1000000;
constexpr std::size_t max_slot_name_size=4096;

std::string read_slot_name(Reader& r){
    return r.cur().kind==Token::String?r.literal():r.ident();
}

void print_slot_name(std::ostream& out,const std::string& name){
    auto word_start=[](unsigned char c){return std::isalpha(c)||c=='_';};
    auto word_part=[&](unsigned char c){return word_start(c)||std::isdigit(c);};
    if(!name.empty()&&word_start(name.front())&&std::all_of(name.begin()+1,name.end(),word_part)){
        out<<name;
        return;
    }

    out<<'"';
    for(char c:name){
        switch(c){
            case '\n':out<<"\\n";break;
            case '\r':out<<"\\r";break;
            case '\t':out<<"\\t";break;
            case '\\':case '"':out<<'\\'<<c;break;
            default:out<<c;break;
        }
    }
    out<<'"';
}

std::vector<LowerStmt> lower_block(Reader& r){
    std::vector<LowerStmt> out;r.need("{");
    while(!r.eat("}")){
        if(r.end())r.error("unterminated lowering block");
        auto k=r.ident();LowerStmt s{};
        if(k=="child"||k=="rest"){s.kind=k=="child"?LowerStmt::Child:LowerStmt::Rest;s.n=r.num();}
        else if(k=="all")s.kind=LowerStmt::All;
        else if(k=="mark"){s.kind=LowerStmt::Mark;s.name=r.ident();}
        else if(k=="with"){s.kind=LowerStmt::With;s.name=r.ident();s.body=lower_block(r);out.push_back(std::move(s));continue;}
        else if(k=="emit"){
            s.kind=LowerStmt::Emit;s.name=r.ident();r.need("(");
            if(!r.eat(")")){do{
                LowerArg a{};
                if(r.cur().kind==Token::Number){a.kind=LowerArg::Immediate;a.n=r.num();}
                else if(r.eat("-")){a.kind=LowerArg::Immediate;a.n=Word{0}-r.num();}
                else {auto f=r.ident();r.need("(");
                    if(f=="value"||f=="slot"){a.kind=f=="value"?LowerArg::Value:LowerArg::Slot;a.n=r.num();}
                    else if(f=="label"){a.kind=LowerArg::Label;a.label=r.ident();}
                    else r.error("unknown lowering operand "+f);
                    r.need(")");
                }s.args.push_back(std::move(a));
            }while(r.eat(","));r.need(")");}
        }else r.error("unknown lowering operation "+k);
        r.need(";");out.push_back(std::move(s));
    }return out;
}
struct Fixup{std::size_t pc,arg,id;};
struct Builder{
    const Machine& m;const std::unordered_map<std::string,std::vector<LowerStmt>>& rules;
    Program p;std::unordered_map<std::string,Word> slots;std::vector<std::optional<Word>> locations;std::vector<Fixup> fixes;
    using Labels=std::unordered_map<std::string,std::size_t>;
    const Node& child(const Node& n,Word i){ensure(i<n.children.size(),"child index out of range in "+n.rule);return n.children[static_cast<std::size_t>(i)];}
    std::size_t label(const Labels& l,const std::string& name){auto it=l.find(name);ensure(it!=l.end(),"unknown scoped label "+name);return it->second;}
    void lower(const Node& n){
        auto it=rules.find(n.rule);ensure(it!=rules.end(),"no lowering rule for "+n.rule);
        Labels labels;block(n,it->second,labels);
    }
    void block(const Node& n,const std::vector<LowerStmt>& b,Labels labels){
        for(auto& s:b){
            if(s.kind==LowerStmt::Child)lower(child(n,s.n));
            else if(s.kind==LowerStmt::All||s.kind==LowerStmt::Rest){
                Word from=s.kind==LowerStmt::Rest?s.n:0;ensure(from<=n.children.size(),"rest index out of range");
                for(std::size_t i=static_cast<std::size_t>(from);i<n.children.size();++i)lower(n.children[i]);
            }else if(s.kind==LowerStmt::With){
                auto l=labels;ensure(!l.count(s.name),"duplicate scoped label "+s.name);
                auto id=locations.size();l[s.name]=id;locations.push_back(std::nullopt);block(n,s.body,l);
                ensure(locations[id].has_value(),"unmarked label "+s.name);
            }else if(s.kind==LowerStmt::Mark){
                auto id=label(labels,s.name);ensure(!locations[id],"duplicate label mark "+s.name);locations[id]=p.code.size();
            }else if(s.kind==LowerStmt::Emit){
                auto id=m.opcode(s.name);auto& ins=m.instructions[id];ensure(ins.operands.size()==s.args.size(),"operand count mismatch: "+s.name);
                Op op{static_cast<std::uint32_t>(id),{}};
                for(std::size_t i=0;i<s.args.size();++i){
                    auto& a=s.args[i];auto k=ins.operands[i].kind;Word v=0;
                    if(a.kind==LowerArg::Label){ensure(k==OperandKind::Target,"label requires target operand");fixes.push_back({p.code.size(),i,label(labels,a.label)});}
                    else if(a.kind==LowerArg::Slot){
                        ensure(k==OperandKind::Slot,"slot() requires slot operand");auto& x=child(n,a.n);ensure(x.rule=="IDENT","slot() expects IDENT");
                        auto it=slots.find(x.text);if(it==slots.end()){ensure(p.slots.size()<m.slots_cap,"too many slots");v=p.slots.size();slots[x.text]=v;p.slots.push_back(x.text);}else v=it->second;
                    }else if(a.kind==LowerArg::Value){ensure(k==OperandKind::Immediate,"value() requires immediate");auto& x=child(n,a.n);ensure(x.rule=="INT","value() expects INT");v=number(x.text);}
                    else {ensure(k==OperandKind::Immediate,"use label() or slot() for non-immediates");v=a.n;}
                    op.args.push_back(v);
                }
                ensure(p.code.size()<max_program_size,"bytecode instruction limit exceeded");p.code.push_back(std::move(op));
            }
        }
    }
};
}
Lowering Lowering::parse(const std::string& src){
    Reader r(src);Lowering l;while(!r.end()){r.need("lower");auto name=r.ident();auto b=lower_block(r);ensure(l.rules_.emplace(name,std::move(b)).second,"duplicate lowering "+name);}return l;
}
void Lowering::validate(const Machine& m,const Grammar& grammar) const {
    // All lowering definitions are checked, including unused alternatives.
    ensure(rules_.count(grammar.start()),"no lowering for start rule");
    for(auto& [rule,body]:rules_){
        ensure(grammar.rules().count(rule)||rule=="INT"||rule=="IDENT"||rule=="STRING","lowering for undefined grammar rule "+rule);
        using Scope=std::unordered_map<std::string,unsigned*>;
        std::function<void(const std::vector<LowerStmt>&,Scope)> visit;
        visit=[&](const auto& b,Scope scope){
            for(auto& s:b){
                if(s.kind==LowerStmt::With){
                    ensure(!scope.count(s.name),"duplicate scoped label "+s.name);
                    unsigned marks=0;auto next=scope;next[s.name]=&marks;visit(s.body,next);
                    ensure(marks==1,"label must have exactly one mark: "+s.name);
                }else if(s.kind==LowerStmt::Mark){
                    ensure(scope.count(s.name),"unknown scoped label "+s.name);++*scope.at(s.name);
                }else if(s.kind==LowerStmt::Emit){
                    const auto& ins=m.instructions[m.opcode(s.name)];
                    ensure(ins.operands.size()==s.args.size(),"operand count mismatch: "+s.name);
                    for(std::size_t i=0;i<s.args.size();++i){
                        auto& a=s.args[i];auto k=ins.operands[i].kind;
                        if(a.kind==LowerArg::Label)ensure(k==OperandKind::Target&&scope.count(a.label),"invalid target label in "+s.name);
                        else if(a.kind==LowerArg::Slot)ensure(k==OperandKind::Slot,"invalid slot operand in "+s.name);
                        else ensure(k==OperandKind::Immediate,"invalid immediate operand in "+s.name);
                    }
                }
            }
        };visit(body,{});
    }
}
Program Lowering::compile(const Machine& m,const Node& n)const{
    Builder b{m,rules_,{},{},{},{}};b.lower(n);
    for(auto& f:b.fixes){ensure(b.locations[f.id].has_value(),"unresolved label");b.p.code[f.pc].args[f.arg]=*b.locations[f.id];}
    verify(m,b.p);return std::move(b.p);
}
VerifyReport verify(const Machine& m,const Program& p){
    ensure(!p.code.empty()&&p.code.size()<=max_program_size,"invalid program size");
    ensure(p.slots.size()<=m.slots_cap,"too many program slots");
    std::set<std::string> names;
    for(const auto& name:p.slots){
        ensure(name.size()<=max_slot_name_size,"slot name too long");
        ensure(names.insert(name).second,"duplicate slot name");
    }
    for(std::size_t pc=0;pc<p.code.size();++pc){
        auto& op=p.code[pc];ensure(op.code<m.instructions.size(),"invalid opcode at "+std::to_string(pc));
        const auto& ins=m.instructions[op.code];ensure(op.args.size()==ins.operands.size(),"invalid operand count at "+std::to_string(pc));
        for(std::size_t i=0;i<op.args.size();++i){
            auto kind=ins.operands[i].kind;
            if(kind==OperandKind::Target)ensure(op.args[i]<p.code.size(),"invalid branch target");
            if(kind==OperandKind::Slot)ensure(op.args[i]<m.slots_cap,"invalid slot index");
        }
        if(ins.falls)ensure(pc+1<p.code.size(),"instruction falls off program");
    }
    VerifyReport report;report.heights.assign(p.code.size(),-1);std::deque<std::size_t> q{0};report.heights[0]=0;
    auto enqueue=[&](std::size_t pc,std::int64_t h){
        if(report.heights[pc]<0){report.heights[pc]=h;q.push_back(pc);}else ensure(report.heights[pc]==h,"inconsistent stack height at join "+std::to_string(pc));
    };
    while(!q.empty()){
        auto pc=q.front();q.pop_front();++report.reachable;const auto& op=p.code[pc];const auto& ins=m.instructions[op.code];
        auto h=static_cast<std::size_t>(report.heights[pc]);
        ensure(h>=ins.take,"bytecode stack underflow at "+std::to_string(pc));
        auto next=h-ins.take+ins.give;
        ensure(next<=m.stack_cap&&h+ins.peak<=m.stack_cap,"bytecode stack overflow at "+std::to_string(pc));
        report.max_stack=std::max({report.max_stack,h+ins.peak,next});
        if(ins.falls)enqueue(pc+1,static_cast<std::int64_t>(next));
        for(auto target:ins.targets)enqueue(op.args[target],static_cast<std::int64_t>(next));
    }return report;
}
std::string disassemble(const Machine& m,const Program& p){
    verify(m,p);std::ostringstream s;
    s.imbue(std::locale::classic());
    for(const auto& name:p.slots){
        s<<".slot ";
        print_slot_name(s,name);
        s<<'\n';
    }
    for(std::size_t i=0;i<p.code.size();++i){auto& op=p.code[i];s<<"L"<<i<<": "<<m.instructions[op.code].name;for(auto a:op.args)s<<" "<<a;s<<"\n";}return s.str();
}
Program assemble(const Machine& m,const std::string& src){
    Program p;
    std::unordered_map<std::string,Word> labels,slots;
    struct Fix { std::size_t pc,arg; OperandKind kind; std::string name; };
    std::vector<Fix> fixes;
    std::istringstream input(src);std::string line;
    while(std::getline(input,line)){
        Reader r(line);if(r.end())continue;
        if(r.eat(".")){
            r.need("slot");
            auto name=read_slot_name(r);
            ensure(r.end(),"trailing slot declaration");
            ensure(p.slots.size()<m.slots_cap,"too many program slots");
            ensure(name.size()<=max_slot_name_size,"slot name too long");
            ensure(slots.emplace(name,p.slots.size()).second,"duplicate slot name");
            p.slots.push_back(std::move(name));
            continue;
        }
        auto name=r.ident();
        if(r.eat(":")){ensure(labels.emplace(name,p.code.size()).second,"duplicate assembly label");if(r.end())continue;name=r.ident();}
        ensure(p.code.size()<max_program_size,"bytecode instruction limit exceeded");
        auto code=m.opcode(name);Op op{static_cast<std::uint32_t>(code),{}};
        for(auto& operand:m.instructions[code].operands){
            if(operand.kind==OperandKind::Target&&r.cur().kind==Token::Word){
                fixes.push_back({p.code.size(),op.args.size(),operand.kind,r.ident()});
                op.args.push_back(0);
            }else if(operand.kind==OperandKind::Slot&&(r.cur().kind==Token::Word||r.cur().kind==Token::String)){
                fixes.push_back({p.code.size(),op.args.size(),operand.kind,read_slot_name(r)});
                op.args.push_back(0);
            }else{
                bool neg=operand.kind==OperandKind::Immediate&&r.eat("-");
                Word x=r.num();
                op.args.push_back(neg?Word{0}-x:x);
            }
        }ensure(r.end(),"trailing assembly tokens");p.code.push_back(std::move(op));
    }
    for(const auto& fix:fixes){
        const auto& names=fix.kind==OperandKind::Target?labels:slots;
        auto it=names.find(fix.name);
        if(it==names.end()){
            const char* kind=fix.kind==OperandKind::Target?"label":"slot";
            throw Diagnostic(std::string("unknown assembly ")+kind+" "+fix.name);
        }
        p.code[fix.pc].args[fix.arg]=it->second;
    }
    verify(m,p);return p;
}
namespace {
void put(std::ostream& out,Word x){for(unsigned i=0;i<8;++i){out.put(static_cast<char>(x&255));x>>=8;}}
Word get(std::istream& in){Word x=0;for(unsigned i=0;i<8;++i){int c=in.get();ensure(c!=EOF,"truncated bytecode");x|=static_cast<Word>(c)<<(i*8);}return x;}
}
void save_bytecode(const Machine& m,const Program& p,const std::filesystem::path& path){
    verify(m,p);
    std::ofstream f(path,std::ios::binary|std::ios::trunc);
    ensure(bool(f),"cannot write bytecode");
    f.write("MACHBC01",8);
    put(f,m.fingerprint());
    put(f,p.slots.size());
    put(f,p.code.size());
    for(const auto& name:p.slots){
        put(f,name.size());
        f.write(name.data(),name.size());
    }
    for(const auto& op:p.code){
        put(f,op.code);
        put(f,op.args.size());
        for(auto arg:op.args)put(f,arg);
    }
    f.close();
    ensure(bool(f),"bytecode write failed");
}
Program load_bytecode(const Machine& m,const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary);
    ensure(bool(f),"cannot read bytecode");
    char magic[8]{};
    f.read(magic,8);
    ensure(f.gcount()==8&&std::string(magic,8)=="MACHBC01","invalid bytecode magic");
    ensure(get(f)==m.fingerprint(),"bytecode machine fingerprint mismatch");
    auto slots=get(f),count=get(f);
    ensure(slots<=m.slots_cap&&count<=max_program_size,"bytecode size limit exceeded");
    ensure(count>0,"invalid program size");

    Program p;
    for(Word i=0;i<slots;++i){
        auto len=get(f);
        ensure(len<=max_slot_name_size,"slot name too long");
        std::string name(len,'\0');
        f.read(name.data(),len);
        ensure(bool(f),"truncated slot name");
        p.slots.push_back(std::move(name));
    }
    for(Word i=0;i<count;++i){
        auto id=get(f),argc=get(f);
        ensure(id<m.instructions.size()&&argc==m.instructions[id].operands.size(),"invalid bytecode instruction");
        Op op{static_cast<std::uint32_t>(id),{}};
        for(Word j=0;j<argc;++j)op.args.push_back(get(f));
        p.code.push_back(std::move(op));
    }
    auto trailing=f.peek();
    ensure(!f.bad(),"bytecode read failed");
    ensure(trailing==EOF,"trailing bytecode data");
    verify(m,p);
    return p;
}
}
