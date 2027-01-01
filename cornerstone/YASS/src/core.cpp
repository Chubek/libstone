#include "yass/sdk.hpp"
#include <Algorithms/Synthesis/JointSygus.hpp>
#include <Algorithms/Synthesis/GeneralWire.hpp>
#include <BottomUpEnumeration.hpp>
#include <smtlib2/session.hpp>
#include "mulib-process.h"
#include "mulib-atomicfile.h"
#include "mulib-sha.h"
#include "mulib-hex.h"
#include "mulib-strbuf.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <charconv>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <unistd.h>
namespace yass {
namespace fs=std::filesystem;
namespace p=Firestone::proof;
namespace h=henpeck::algorithms::synthesis;
namespace g=henpeck::algorithms::synthesis::general;
namespace s=libstone::firestone::synth;
using Word=std::uint64_t;
static void require(bool ok, std::string msg){if(!ok)throw std::runtime_error(std::move(msg));}
std::string home(){
    if(auto* dir=std::getenv("YASS_HOME"))return fs::absolute(dir).string();
    return YASS_HOME;
}
std::string read_text(const std::string& path, size_t max){
    std::ifstream f(path,std::ios::binary);require(bool(f),"cannot open "+path);
    std::string data;char b[8192];
    while(f){f.read(b,sizeof b);auto n=static_cast<size_t>(f.gcount());require(n<=max-data.size(),"input exceeds limit: "+path);data.append(b,n);}
    require(f.eof(),"read failed: "+path);return data;
}
static void write(const fs::path& path,std::string_view bytes){
    require(mulib_atomicfile_write(path.c_str(),bytes.data(),bytes.size())!=0,"cannot write "+path.string());
}
static std::string sha(std::string_view data){
    unsigned char hash[32];char hex[65];
    require(mulib_sha256(data.data(),data.size(),hash)!=0,"SHA-256 failed");
    require(mulib_hex_encode(hash,sizeof hash,hex,sizeof hex)==64,"hex failed");
    return hex;
}
struct TempFile {
    FILE* f=std::tmpfile();
    TempFile(){require(f!=nullptr,"tmpfile failed");}
    ~TempFile(){std::fclose(f);}
    TempFile(const TempFile&)=delete;
    TempFile& operator=(const TempFile&)=delete;
    int fd() const {return fileno(f);}
    void load(std::string_view data){require(fwrite(data.data(),1,data.size(),f)==data.size()&&fflush(f)==0&&fseek(f,0,SEEK_SET)==0,"temporary input failed");}
    std::string read(size_t max){
        require(fseek(f,0,SEEK_SET)==0,"temporary output seek failed");
        std::string out;char b[8192];size_t n;
        while((n=fread(b,1,sizeof b,f))!=0){require(n<=max-out.size(),"child output exceeds limit");out.append(b,n);}
        require(!ferror(f),"child output failed");return out;
    }
};
// No shell or user-controlled command interpolation. Bound both elapsed time
// and retained output. The invoked tools are trusted local executables.
static std::string process(const std::vector<std::string>& argv,std::string_view input={},size_t max=16*1024*1024,int seconds=60){
    TempFile in,out;in.load(input);std::vector<const char*> args;
    for(const auto& a:argv)args.push_back(a.c_str());
    mulib_process_t child;mulib_process_init(&child);
    mulib_process_io_t io{in.fd(),out.fd(),-1};
    require(mulib_process_spawn(&child,args.front(),args.data(),args.size(),&io)==MULIB_PROCESS_OK,"cannot spawn "+argv.front());
    mulib_process_status_t status{};
    auto end=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);
    for(;;){
        int rc=mulib_process_wait(&child,&status,1);
        if(rc==MULIB_PROCESS_OK)break;
        if(rc!=MULIB_PROCESS_RUNNING||std::chrono::steady_clock::now()>=end){
            if(child.pid)mulib_process_terminate(&child,&status);
            throw std::runtime_error("child failed or timed out: "+argv.front());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    require(status.exited&&status.exit_code==0,"child rejected input: "+argv.front());
    return out.read(max);
}
static std::string frontend(const char* grammar,std::string_view source){
    require(source.size()<=65536&&source.find('\0')==std::string_view::npos,"invalid or oversized source");
    auto root=fs::path(home());
    return process({(root/"../NeoTMG/bin/neotmg").string(),"translate","--full","--steps","1000000",
        (root/"grammar"/grammar).string()},source,65536);
}
static bool ident(std::string_view x){
    auto alpha=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';};
    if(x.empty()||x.size()>64||!alpha(x[0]))return false;
    for(char c:x)if(!alpha(c)&&!(c>='0'&&c<='9'))return false;
    return x!="all"&&x!="Makefile"&&x!="SHA256SUMS";
}
static Word number(std::string_view text,Word max){
    Word x=0;require(!text.empty(),"missing number");
    auto r=std::from_chars(text.data(),text.data()+text.size(),x);
    require(r.ec==std::errc{}&&r.ptr==text.data()+text.size()&&x<=max,"number out of range: "+std::string(text));return x;
}
using Row=std::vector<std::string>;
static std::vector<Row> rows(std::string_view text){
    std::istringstream lines{std::string(text)};std::string line;std::vector<Row> out;
    while(std::getline(lines,line)){std::istringstream words(line);Row r;std::string w;while(words>>w)r.push_back(w);if(!r.empty())out.push_back(std::move(r));}
    return out;
}
struct Operator {const char* name; p::Op op; const char* smt; const char* c; unsigned arity;};
static constexpr Operator ops[]={
    {"add",p::Op::Add,"bvadd","+",2},{"sub",p::Op::Sub,"bvsub","-",2},
    {"mul",p::Op::Mul,"bvmul","*",2},{"and",p::Op::BvAnd,"bvand","&",2},
    {"or",p::Op::BvOr,"bvor","|",2},{"xor",p::Op::BvXor,"bvxor","^",2},
    {"not",p::Op::BvNot,"bvnot","~",1},{"neg",p::Op::Neg,"bvneg","-",1}
};
static const Operator& op(std::string_view name){for(auto& x:ops)if(name==x.name)return x;throw std::runtime_error("unknown operator: "+std::string(name));}
static const Operator& op(p::Op k){for(auto& x:ops)if(k==x.op)return x;throw std::runtime_error("unsupported word term");}
struct Profile {
    std::string name,arch,domain="cli_word",seed;unsigned width=0,arity=0,height=0,limit=0;
    std::vector<std::string> operators;std::vector<Word> constants;
    Word mask() const{return (Word{1}<<width)-1;}
    p::Type type()const{return p::Type::bits(width);}
    p::Term lit(Word w)const{return p::Term::number(p::Integer(static_cast<int64_t>(w)),type());}
    std::vector<p::Term> formals() const {std::vector<p::Term> v;for(unsigned i=0;i<arity;++i)v.push_back(p::Term::free("x"+std::to_string(i),type()));return v;}
    std::string canonical() const {
        std::ostringstream o;o<<"synthesizer "<<name<<"\ndomain "<<domain<<"\n";
        if(domain=="joint_sygus"){
            o<<"height "<<height<<"\nlimit "<<limit<<"\narch "<<arch<<"\n";
            std::istringstream lines(seed);std::string line;
            while(std::getline(lines,line))o<<"sygus "<<line<<"\n";
            o<<"end\n";return o.str();
        }
        o<<"width "<<width<<"\narity "<<arity<<"\nheight "<<height<<"\nlimit "<<limit<<"\narch "<<arch<<"\n";
        for(auto& x:operators)o<<"operator "<<x<<"\n";
        for(auto x:constants)o<<"constant "<<x<<"\n";
        o<<"end\n";return o.str();
    }
};
static Profile profile(std::string_view text){
    auto r=rows(text);require(r.size()>=6,"missing profile declarations");Profile a;
    auto val=[&](size_t i,const char* key){require(r[i].size()==2&&r[i][0]==key,"expected "+std::string(key));return r[i][1];};
    a.name=val(0,"synthesizer");require(ident(a.name),"invalid synthesizer name");
    a.domain=val(1,"domain");
    if(a.domain=="joint_sygus"){
        a.height=number(val(2,"height"),3);a.limit=number(val(3,"limit"),20000);a.arch=val(4,"arch");
        require(a.height&&a.limit&&a.arch=="portable","joint_sygus requires positive bounds and portable arch");
        for(size_t i=5;i+1<r.size();++i){
            require(r[i].size()>=2&&r[i][0]=="sygus","expected SyGuS declaration");
            for(size_t k=1;k<r[i].size();++k){if(k>1)a.seed+=' ';a.seed+=r[i][k];}
            a.seed+='\n';
        }
        require(r.back()==Row{"end"}&&!a.seed.empty(),"missing SyGuS source");return a;
    }
    require(a.domain=="cli_word"&&r.size()>=8,"unsupported domain or incomplete profile");
    a.width=number(val(2,"width"),32);require(a.width==8||a.width==16||a.width==32,"width must be 8, 16 or 32");
    a.arity=number(val(3,"arity"),4);require(a.arity>=1,"arity must be positive");
    a.height=number(val(4,"height"),3);require(a.height>=1,"height must be positive");
    a.limit=number(val(5,"limit"),20000);require(a.limit>=1,"limit must be positive");
    a.arch=val(6,"arch");require(a.arch=="portable"||a.arch=="amd64"||a.arch=="aarch64"||a.arch=="riscv64","unsupported ArchML profile");
    std::set<std::string> seen;std::set<Word> nums;
    for(size_t i=7;i+1<r.size();++i){
        require(r[i].size()==2,"invalid production");
        if(r[i][0]=="operator"){op(r[i][1]);require(seen.insert(r[i][1]).second,"duplicate operator");a.operators.push_back(r[i][1]);}
        else if(r[i][0]=="constant"){auto v=number(r[i][1],a.mask());require(nums.insert(v).second,"duplicate constant");a.constants.push_back(v);}
        else throw std::runtime_error("unknown production");
    }
    require(r.back()==Row{"end"}&&a.constants.size()<=16,"invalid end or too many constants");return a;
}
static bool proof_sort(const p::Type& t){return t.kind()==p::Sort::Bool||(t.kind()==p::Sort::BitVector&&t.width()<=32);}
static void proof_domain(const g::Domain& d){
    require(!d.targets.empty()&&d.targets.size()<=8,"joint target count limit");
    for(auto& t:d.targets){
        require(t.formals.size()<=8,"joint parameter limit");
        for(auto& f:t.formals)require(proof_sort(f.type()),"joint_sygus supports Bool and bitvectors up to 32 bits");
        for(auto& c:t.categories)require(proof_sort(c.type),"unsupported joint category sort");
    }
}
static void check_product(const g::Plan& plan,size_t limit){
    size_t product=1;
    for(auto& f:plan.frontiers()){
        require(!f.empty()&&f.size()<=limit/product,"plan frontier product exceeds candidate limit");
        product*=f.size();
    }
}
static g::Plan plan_for(const Profile& a){
    if(a.domain=="joint_sygus"){
        auto parsed=g::parse_joint_sygus(a.seed);proof_domain(parsed.domain);
        g::Plan plan(p::Theory{},std::move(parsed.domain),a.height);
        p::Budget budget;plan.validate_problem(parsed.problem,budget);
        check_product(plan,a.limit);return plan;
    }
    auto formals=a.formals();h::Nonterminal nt{"W",a.type(),{}};
    for(auto& v:formals)nt.productions.push_back(h::Production::leaf(v));
    for(auto v:a.constants)nt.productions.push_back(h::Production::leaf(a.lit(v)));
    for(auto& name:a.operators){auto& x=op(name);nt.productions.push_back(h::Production::operation(x.op,std::vector<std::string>(x.arity,"W")));}
    g::Domain d{{g::from_scalar("utility",h::Grammar{"W",{std::move(nt)}},formals)}};
    // Reject oversized plans rather than silently truncate their grammars.
    g::Plan plan(p::Theory{},std::move(d),a.height);
    require(!plan.frontiers().front().empty()&&plan.frontiers().front().size()<=a.limit,"plan frontier exceeds candidate limit");
    return plan;
}
struct Example{std::vector<Word> args;Word result;};
struct Utility {
    std::string name;std::vector<Example> examples;
    std::optional<p::Term> contract;
};
static p::Term expression(const Row& r,const Profile& a){
    auto vars=a.formals();std::vector<p::Term> stack;
    require(r.size()<=65,"contract token limit");
    for(size_t i=1;i<r.size();++i){
        const auto& w=r[i];
        if(w.size()>1&&w[0]=='x'&&w[1]>='0'&&w[1]<='9'){
            auto j=number(std::string_view(w).substr(1),a.arity-1);stack.push_back(vars[j]);
        } else if(!w.empty()&&w[0]>='0'&&w[0]<='9')stack.push_back(a.lit(number(w,a.mask())));
        else{
            auto& o=op(w);require(stack.size()>=o.arity,"contract stack underflow");
            auto first=stack.end()-o.arity;std::vector<p::Term> operands(first,stack.end());stack.erase(first,stack.end());
            stack.push_back(p::Term::apply(o.op,std::move(operands)));
        }
    }
    require(stack.size()==1,"contract must return one word");return stack.back();
}
static Utility utility(std::string_view text,const Profile& a){
    auto r=rows(text);require(r.size()>=3&&r.front().size()==2&&r.front()[0]=="utility"&&ident(r.front()[1])&&r.back()==Row{"end"},"invalid utility");
    Utility u;u.name=r.front()[1];std::map<std::vector<Word>,Word> seen;
    for(size_t i=1;i+1<r.size();++i){
        if(r[i][0]=="example"){
            require(r[i].size()==a.arity+2&&!u.contract,"example arity/order mismatch");
            Example e;for(unsigned j=0;j<a.arity;++j)e.args.push_back(number(r[i][j+1],a.mask()));
            e.result=number(r[i].back(),a.mask());
            auto [it,ok]=seen.emplace(e.args,e.result);require(ok||it->second==e.result,"contradictory examples");
            if(ok)u.examples.push_back(std::move(e));
        }else if(r[i][0]=="contract"){require(!u.contract,"duplicate contract");u.contract=expression(r[i],a);}
        else throw std::runtime_error("invalid utility declaration");
    }
    require(!u.examples.empty()&&u.examples.size()<=32,"requires 1 to 32 unique examples");return u;
}
static Word eval(const p::Term& t,const Profile& a,const std::vector<Word>& args){
    if(t.op()==p::Op::Free)return args.at(number(std::string_view(t.symbol()).substr(1),a.arity-1));
    if(t.op()==p::Op::Number)return number(t.symbol(),a.mask());
    auto x=eval(t.args().at(0),a,args);Word y=t.args().size()==2?eval(t.args()[1],a,args):0,v=0;
    switch(t.op()){
        case p::Op::Add:v=x+y;break;case p::Op::Sub:v=x-y;break;case p::Op::Mul:v=x*y;break;
        case p::Op::BvAnd:v=x&y;break;case p::Op::BvOr:v=x|y;break;case p::Op::BvXor:v=x^y;break;
        case p::Op::BvNot:v=~x;break;case p::Op::Neg:v=Word{0}-x;break;
        default:throw std::runtime_error("invalid evaluator term");
    }
    return v&a.mask();
}
static g::Problem problem(const Profile& a,const Utility& u){
    std::vector<g::Call> calls;std::vector<p::Term> conjuncts;
    auto add=[&](std::vector<p::Term> inputs,p::Term expected){
        auto result=p::Term::free("out"+std::to_string(calls.size()),a.type());
        calls.push_back({0,result,std::move(inputs)});conjuncts.push_back(p::equal(result,expected));
    };
    for(auto& e:u.examples){std::vector<p::Term> xs;for(auto v:e.args)xs.push_back(a.lit(v));add(std::move(xs),a.lit(e.result));}
    auto inputs=u.contract?a.formals():std::vector<p::Term>{};
    if(u.contract)add(inputs,*u.contract);
    auto goal=conjuncts.front();for(size_t i=1;i<conjuncts.size();++i)goal=p::binary(p::Op::And,goal,conjuncts[i]);
    return {std::move(inputs),std::move(calls),{{},goal}};
}
static std::string smt_sort(const p::Type& t){
    require(proof_sort(t),"unsupported SMT sort");
    return t.kind()==p::Sort::Bool?"Bool":"(_ BitVec "+std::to_string(t.width())+")";
}
static std::string smt(const p::Term& t,const std::map<p::Term,std::string>& names){
    std::string symbol;
    switch(t.op()){
        case p::Op::Free:return names.at(t);
        case p::Op::Number:return "(_ bv"+t.symbol()+" "+std::to_string(t.type().width())+")";
        case p::Op::True:return "true";case p::Op::False:return "false";
        case p::Op::Equal:symbol="=";break;case p::Op::And:symbol="and";break;
        case p::Op::Or:symbol="or";break;case p::Op::Not:symbol="not";break;
        case p::Op::Imp:symbol="=>";break;
        case p::Op::BvShl:symbol="bvshl";break;case p::Op::BvLShr:symbol="bvlshr";break;
        case p::Op::BvUlt:symbol="bvult";break;case p::Op::BvUle:symbol="bvule";break;
        default:symbol=op(t.op()).smt;break;
    }
    std::string result="("+symbol;for(auto& x:t.args())result+=" "+smt(x,names);return result+")";
}
static std::string smt_script(const g::Plan& plan,const g::Problem& task,const g::Candidate& candidate,bool counterexample=true){
    p::Budget budget;auto goal=plan.goal(task,candidate,budget);
    std::string script="(set-logic QF_BV)\n";std::map<p::Term,std::string> names;
    for(auto& v:task.inputs){auto n="yass_in_"+std::to_string(names.size());names.emplace(v,n);script+="(declare-const "+n+" "+smt_sort(v.type())+")\n";}
    for(auto& assumption:goal.assumptions)script+="(assert "+smt(assumption,names)+")\n";
    if(counterexample)script+="(assert (not "+smt(goal.conclusion,names)+"))\n";
    return script+"(check-sat)\n";
}
static std::string verdict(std::string_view script){
    smtlib2::Session session;auto replies=session.execute(std::string(script));
    require(!replies.empty()&&replies.back().kind==smtlib2::ResponseKind::check_result,"SMTLIB2 missing check-sat response");
    return replies.back().text;
}
static bool unsat(std::string_view script){return verdict(script)=="unsat";}
static size_t cost(const p::Term& t){size_t n=1;for(auto& x:t.args())n+=cost(x);return n;}
static g::Evidence search(const Profile& a,const g::Plan& plan,const Utility& u,const g::Problem& task){
    for(auto& e:u.examples)if(u.contract)require(eval(*u.contract,a,e.args)==e.result,"contract contradicts example");
    const auto& frontier=plan.frontiers().at(0);std::vector<p::Term> seeds(frontier.begin(),frontier.end());
    std::optional<g::Evidence> answer;unsigned proof_checks=0;
    auto accepted=[&](const p::Term& t){
        for(auto& e:u.examples)if(eval(t,a,e.args)!=e.result)return false;
        if(++proof_checks>128)throw std::runtime_error("verification attempt limit");
        if(!unsat(smt_script(plan,task,{t})))return false;
        // The actual Henpeck plan is consulted for goal construction and
        // membership. Solver claims are never certificates.
        p::Budget b;auto goal=plan.goal(task,{t},b);
        auto proof=h::default_verifier()(plan.theory(),goal,{},p::Limits{});
        if(!proof||!g::verify(plan,task,{t},*proof))return false;
        g::Evidence e;e.candidate=g::Candidate{t};e.proof=std::move(proof);answer=std::move(e);return true;
    };
    auto found=s::enumeration::first<p::Term>(seeds,cost,
        [](const p::Term&){return std::vector<p::Term>{};},accepted,
        s::Budget::bounded(a.limit,a.limit,64,a.limit,0),
        [](const p::Term& t){return std::hash<std::string>{}(t.key());},std::equal_to<p::Term>{});
    require(found.status==s::SearchStatus::Found&&answer.has_value(),"no checked candidate in bounded search: "+found.diagnostic);
    return std::move(*answer);
}
// General multi-target synthesis, over the reusable Henpeck plan. Candidate
// tuples are rank-ordered by LibSynth; each admitted candidate is checked
// independently by SMTLIB2 and the proof kernel. No domain-specific C emitter
// is used in this profile.
static g::Evidence search_joint(const Profile& a,const g::Plan& plan,const g::Problem& task){
    for(auto& v:task.inputs)require(proof_sort(v.type()),"unsupported joint input sort");
    std::vector<g::Candidate> seeds;p::Budget budget;
    g::tuples(plan,budget,[&](const g::Candidate& c){require(seeds.size()<a.limit,"candidate tuple limit");seeds.push_back(c);});
    require(!seeds.empty(),"empty joint frontier");
    require(verdict(smt_script(plan,task,seeds.front(),false))=="sat","joint assumptions unsatisfiable or unknown");
    std::optional<g::Evidence> answer;unsigned checks=0;
    auto accepted=[&](const g::Candidate& c){
        if(++checks>512)throw std::runtime_error("joint solver attempt limit");
        if(!unsat(smt_script(plan,task,c)))return false;
        p::Budget b;auto goal=plan.goal(task,c,b);
        auto proof=h::default_verifier()(plan.theory(),goal,{},p::Limits{});
        if(!proof||!g::verify(plan,task,c,*proof))return false;
        g::Evidence e;e.candidate=c;e.proof=std::move(proof);answer=std::move(e);return true;
    };
    auto found=s::enumeration::first<g::Candidate>(seeds,[](const g::Candidate& c){
        size_t n=0;for(auto& t:c)n+=cost(t);return n;
    },[](const g::Candidate&){return std::vector<g::Candidate>{};},accepted,
    s::Budget::bounded(a.limit,a.limit,128,a.limit,0),[](const g::Candidate& c){
        size_t hash=0;for(auto& t:c)hash=(hash*31)^std::hash<std::string>{}(t.key());return hash;
    },std::equal_to<g::Candidate>{});
    require(found.status==s::SearchStatus::Found&&answer.has_value(),"no checked joint candidate: "+found.diagnostic);
    return std::move(*answer);
}
static std::string joint_text(const g::Plan& plan,const g::Candidate& c){
    std::string out;for(size_t i=0;i<c.size();++i)out+=plan.domain().targets[i].name+": "+p::print(c[i])+"\n";return out;
}
static std::string c_expr(const p::Term& t){
    if(t.op()==p::Op::Free)return t.symbol();
    if(t.op()==p::Op::Number)return "UINT64_C("+t.symbol()+")";
    auto& x=op(t.op());
    return "(("+std::string(x.arity==1?x.c:"")+c_expr(t.args()[0])+
        (x.arity==2?std::string(" ")+x.c+" "+c_expr(t.args()[1]):"")+") & MASK)";
}
static std::string c_source(const Profile& a,const Utility& u,const p::Term& term){
    // uint64_t arithmetic is modulo 2^64; masking after every node gives
    // exactly the configured unsigned word semantics, including negation.
    std::ostringstream out;
    out<<"/* YASS generated unsigned "<<a.width<<"-bit CLI. */\n#include <stdint.h>\n#include <inttypes.h>\n#include <stdio.h>\n#include <string.h>\n#define MASK UINT64_C("<<a.mask()<<")\n";
    out<<"static int parse_word(const char *s, uint64_t *v) {\n"
          "    if (!*s) return 0;\n    uint64_t x=0;\n    for (; *s; ++s) {\n"
          "        if (*s<'0'||*s>'9') return 0;\n        unsigned d=(unsigned)(*s-'0');\n"
          "        if (d>MASK || x>(MASK-d)/10) return 0;\n        x=x*10+d;\n    }\n    *v=x; return 1;\n}\n";
    out<<"int main(int argc, char **argv) {\n"
          "    if (argc==2 && !strcmp(argv[1],\"--help\")) { puts(\"usage: "<<u.name;
    for(unsigned i=0;i<a.arity;++i)out<<" x"<<i;
    out<<" (unsigned "<<a.width<<"-bit decimal)\"); return 0; }\n"
        <<"    if (argc!="<<a.arity+1<<") { fputs(\"wrong argument count\\n\", stderr); return 2; }\n";
    for(unsigned i=0;i<a.arity;++i)out<<"    uint64_t x"<<i<<"; if(!parse_word(argv["<<i+1<<"], &x"<<i<<")) { fputs(\"invalid word\\n\",stderr); return 2; }\n";
    out<<"    return printf(\"%\" PRIu64 \"\\n\", (uint64_t)("<<c_expr(term)<<"))<0 ? 1 : 0;\n}\n";return out.str();
}
static std::string cpp_bytes(std::string_view data){
    // Millstone string buffer + hex encoding: no source syntax injection.
    mulib_strbuf_t b;mulib_strbuf_init(&b);
    try{
        auto put=[&](std::string_view s){require(mulib_strbuf_append_n(&b,s.data(),s.size())!=0,"string buffer allocation");};
        put("\"");for(unsigned char c:data){char hex[3];require(mulib_hex_encode(&c,1,hex,3)==2,"hex encoding");put("\\x");put(std::string_view(hex,2));}put("\"");
        std::string out(b.data,b.length);mulib_strbuf_free(&b);return out;
    } catch(...){mulib_strbuf_free(&b);throw;}
}
struct Bundle {
    fs::path path;bool committed=false;
    explicit Bundle(const std::string& p):path(fs::absolute(p)){require(fs::create_directory(path),"output directory exists or cannot be created");}
    ~Bundle(){if(!committed){std::error_code e;fs::remove_all(path,e);}}
    void add(std::string_view name,std::string_view bytes){write(path/std::string(name),bytes);}
    void manifest(const std::vector<std::string>& files){
        std::string m;for(auto& f:files)m+=sha(read_text((path/f).string()))+"  "+f+"\n";
        add("SHA256SUMS",m);committed=true;
    }
};
static std::string archdb(const Profile& a){
    if(a.arch=="portable")return {};
    const auto root=fs::path(home())/"../../archstone/ArchML";
    const auto spec=a.arch=="riscv64" ? root/"stdspec/riscv/rv64i.arch" : root/"stdspec"/a.arch/"root.arch";
    return process({(root/"tools/archmlc").string(),spec.string()},{},16*1024*1024);
}
struct Job::Impl {
    std::string mode,input,output,embedded_profile,embedded_plan,raw,canonical;
    unsigned stage=0;std::optional<Profile> a;std::optional<g::Plan> plan;
    std::optional<Utility> u;std::optional<g::Problem> task;std::optional<g::Evidence> proof;
    std::string serialized,arch;
    void next(unsigned expected){require(stage==expected,"invalid job phase");}
};
Job::Job(std::string mode,std::string input,std::string output,std::string_view profile,std::string_view plan):
    p_(std::make_unique<Impl>()){
    p_->mode=std::move(mode);p_->input=std::move(input);p_->output=std::move(output);p_->embedded_profile=profile;p_->embedded_plan=plan;
    require(p_->mode=="generate"||p_->mode=="utility"||p_->mode=="replay","unsupported job mode");
}
Job::~Job()=default;Job::Job(Job&&) noexcept=default;Job& Job::operator=(Job&&) noexcept=default;
void Job::parse(){
    auto& j=*p_;j.next(0);j.raw=read_text(j.input,65536);
    if(j.mode=="generate"){j.canonical=frontend("Yass.nt",j.raw);j.a=profile(j.canonical);}
    else{j.a=profile(j.embedded_profile);
        if(j.a->domain=="cli_word"){j.canonical=frontend("Utility.nt",j.raw);j.u=utility(j.canonical,*j.a);}
        else j.canonical=j.raw;}
    j.stage=1;
}
void Job::synthesize(){
    auto& j=*p_;j.next(1);j.plan=plan_for(*j.a);j.serialized=g::serialize_plan(*j.plan);
    if(j.mode=="generate"){j.arch=archdb(*j.a);}
    else{
        require(j.serialized==j.embedded_plan,"embedded plan/profile mismatch");
        if(j.a->domain=="cli_word")j.task=problem(*j.a,*j.u);
        else{
            auto parsed=g::parse_joint_sygus(j.canonical);proof_domain(parsed.domain);
            g::Plan requested(p::Theory{},std::move(parsed.domain),j.a->height);
            require(g::serialize_plan(requested)==j.serialized,"dynamic SyGuS grammar differs from frozen plan");
            j.task=std::move(parsed.problem);
        }
        if(j.mode=="replay")j.proof=g::deserialize_evidence(read_text((fs::path(j.output)/"evidence.hge").string()));
        else if(j.u)j.proof=search(*j.a,*j.plan,*j.u,*j.task);
        else j.proof=search_joint(*j.a,*j.plan,*j.task);
    }
    j.stage=2;
}
void Job::verify(){
    auto& j=*p_;j.next(2);
    if(j.mode=="generate"){
        auto reloaded=g::deserialize_plan(j.serialized);
        require(g::serialize_plan(reloaded)==j.serialized,"plan replay mismatch");
    }else{
        require(j.proof->candidate&&j.proof->candidate->size()==j.plan->domain().targets.size()&&j.proof->proof,"missing candidate proof");
        auto r=g::replay(*j.plan,*j.task,g::Cost{},*j.proof);
        require(r.status==p::Status::Checked,"Henpeck replay rejected: "+r.message);
        if(!j.u)require(verdict(smt_script(*j.plan,*j.task,*j.proof->candidate,false))=="sat","joint assumptions unsatisfiable or unknown");
        require(unsat(smt_script(*j.plan,*j.task,*j.proof->candidate)),"SMTLIB2 replay did not yield unsat");
        if(j.mode=="replay"){
            auto dir=fs::path(j.output);
            if(j.u)require(read_text((dir/"utility.c").string())==c_source(*j.a,*j.u,j.proof->candidate->front()),"C source does not match checked candidate");
            auto candidate=j.u?p::print(j.proof->candidate->front())+"\n":joint_text(*j.plan,*j.proof->candidate);
            require(read_text((dir/"candidate.txt").string())==candidate,"candidate display mismatch");
            require(read_text((dir/"candidate.fsp").string())==p::serialize(*j.proof->proof),"proof artifact mismatch");
            require(read_text((dir/"plan.sha256").string())==sha(j.serialized)+"\n","plan digest mismatch");
            require(read_text((dir/"check.smt2").string())==smt_script(*j.plan,*j.task,*j.proof->candidate),"SMT script mismatch");
        }
    }
    j.stage=3;
}
void Job::emit(){
    auto& j=*p_;j.next(3);
    if(j.mode=="replay"){j.stage=4;return;}
    Bundle b(j.output);
    if(j.mode=="generate"){
        auto profile=j.a->canonical();
        b.add("profile.yass",profile);b.add("plan.hgp",j.serialized);
        b.add("factory.hpp",g::emit_cpp(*j.plan,j.a->name));
        std::string cpp="#include <yass/sdk.hpp>\nint main(int argc,char** argv){\nreturn yass::generated_main("+cpp_bytes(profile)+","+cpp_bytes(j.serialized)+",argc,argv);\n}\n";
        b.add("generator.cpp",cpp);
        b.add("Makefile","CXX = c++\nYASS_ROOT ?= ../../..\nCXXFLAGS = -O2 -std=c++20\nall: "+j.a->name+"\n"+j.a->name+": generator.cpp\n\t$(CXX) $(CXXFLAGS) -I\"$(YASS_ROOT)/include\" generator.cpp \"$(YASS_ROOT)/build/libyass.a\" -pthread -o $@\n");
        std::vector<std::string> files{"profile.yass","plan.hgp","factory.hpp","generator.cpp","Makefile"};
        if(!j.arch.empty()){b.add("target.archdb.json",j.arch);files.push_back("target.archdb.json");}
        // Compile the actual specialized synthesizer using the already built SDK.
        process({"make","-C",b.path.string(),"YASS_ROOT="+home()}, {}, 1024*1024,120);
        files.push_back(j.a->name);b.manifest(files);
    }else if(!j.u){
        b.add("candidate.txt",joint_text(*j.plan,*j.proof->candidate));
        b.add("evidence.hge",g::serialize_evidence(*j.proof));b.add("candidate.fsp",p::serialize(*j.proof->proof));
        b.add("check.smt2",smt_script(*j.plan,*j.task,*j.proof->candidate));b.add("input.sl",j.canonical);
        b.add("plan.sha256",sha(j.serialized)+"\n");
        b.manifest({"candidate.txt","evidence.hge","candidate.fsp","check.smt2","input.sl","plan.sha256"});
    }else{
        auto& term=j.proof->candidate->front();
        b.add("utility.c",c_source(*j.a,*j.u,term));b.add("candidate.txt",p::print(term)+"\n");
        b.add("evidence.hge",g::serialize_evidence(*j.proof));b.add("candidate.fsp",p::serialize(*j.proof->proof));
        b.add("check.smt2",smt_script(*j.plan,*j.task,{term}));b.add("input.util",j.canonical);
        b.add("plan.sha256",sha(j.serialized)+"\n");
        b.add("Makefile","CC = cc\nCFLAGS = -std=c11 -O2 -Wall -Wextra\nall: "+j.u->name+"\n"+j.u->name+": utility.c\n\t$(CC) $(CFLAGS) utility.c -o $@\n");
        process({"make","-C",b.path.string()}, {}, 1024*1024,60);
        for(const auto& e:j.u->examples){
            std::vector<std::string> argv{(b.path/j.u->name).string()};
            for(auto arg:e.args)argv.push_back(std::to_string(arg));
            require(process(argv,{},128,10)==std::to_string(e.result)+"\n","compiled utility failed example replay");
        }
        b.manifest({"utility.c","candidate.txt","evidence.hge","candidate.fsp","check.smt2","input.util","plan.sha256","Makefile",j.u->name});
    }
    j.stage=4;
}
void Job::run(){parse();synthesize();verify();emit();}
int generated_main(std::string_view profile,std::string_view plan,int argc,char** argv){
    try{
        if(argc!=4||(std::string_view(argv[1])!="synthesize"&&std::string_view(argv[1])!="replay")){
            std::cerr<<"usage: "<<argv[0]<<" synthesize|replay INPUT.util OUTPUT_DIR\n";return 2;
        }
        Job job(std::string_view(argv[1])=="replay"?"replay":"utility",argv[2],argv[3],profile,plan);job.run();
        std::cout<<"checked "<<argv[3]<<"\n";return 0;
    }catch(const std::exception& e){std::cerr<<"YASS: "<<e.what()<<"\n";return 1;}
}
int native_main(int argc,char** argv){
    if(argc!=4||std::string_view(argv[1])!="generate"){std::cerr<<"usage: yass-native generate INPUT.yass OUTPUT_DIR\n";return 2;}
    try {Job job("generate",argv[2],argv[3]);job.run();return 0;}
    catch(const std::exception& e){std::cerr<<"YASS: "<<e.what()<<"\n";return 1;}
}
}
