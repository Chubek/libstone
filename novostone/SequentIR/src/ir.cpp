#include "sequentir/ir.hpp"
#include "sequentir/analysis.hpp"
#include "firestone/libtype/TypeLayout.hpp"
#include <algorithm>
#include <charconv>
#include <deque>
#include <locale>
#include <set>
#include <sstream>
#include <streambuf>
#include <string_view>
#include <limits>
namespace sequentir {
namespace {
constexpr std::size_t text_limit = 8 * 1024 * 1024;

void require(bool ok,const std::string& msg) { if(!ok) throw Error(msg); }
bool ident(const std::string& s) {
    auto letter = [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_'; };
    return !s.empty() && letter(s.front()) &&
        std::all_of(s.begin() + 1, s.end(), [&](char c) { return letter(c) || (c >= '0' && c <= '9'); });
}
bool module_name(const std::string& s) {
    std::istringstream in(s); std::string part;
    if(s.empty() || s.back()=='.') return false;
    while(std::getline(in,part,'.')) if(!ident(part)) return false;
    return true;
}
Binding binding(const std::string& s) {
    auto i=s.find(':'); require(i!=std::string::npos,"expected name:type: "+s);
    Binding b{s.substr(0,i),Type::parse(s.substr(i+1))}; require(ident(b.name),"invalid binding name: "+b.name); return b;
}
bool read_line(std::istream& in, std::string& line, std::size_t& remaining) {
    line.clear();
    if (!std::istream::sentry(in, true)) return false;
    using Traits = std::istream::traits_type;
    auto* buffer = in.rdbuf();
    const auto delimiter = in.widen('\n');
    bool extracted = false;
    bool comment = false;
    bool over_limit = false;
    try {
        while (remaining != 0) {
            auto next = buffer->sbumpc();
            if (Traits::eq_int_type(next, Traits::eof())) break;
            --remaining;
            extracted = true;
            auto c = Traits::to_char_type(next);
            if (c == delimiter) return true;
            if (c == '#') comment = true;
            if (!comment) line += c;
        }
        // Check for excess input without consuming it or growing the line buffer.
        if (remaining == 0)
            over_limit = !Traits::eq_int_type(buffer->sgetc(), Traits::eof());
    } catch (...) {
        // Preserve the stream's badbit exception behavior for read failures.
        if (in.exceptions() & std::ios::badbit) {
            try { in.setstate(std::ios::badbit); } catch (const std::ios_base::failure&) {}
            throw;
        }
        in.setstate(std::ios::badbit);
        return false;
    }
    if (over_limit) throw Error("input exceeds 8 MiB");
    in.setstate(extracted ? std::ios::eofbit : std::ios::eofbit | std::ios::failbit);
    return extracted;
}

std::vector<std::string> tokens(const std::string& s) {
    const std::locale locale;
    const auto& ctype = std::use_facet<std::ctype<char>>(locale);
    const auto* end = s.data() + s.size();
    auto* start = ctype.scan_not(std::ctype_base::space, s.data(), end);
    std::vector<std::string> v;
    while (start != end) {
        auto* next = ctype.scan_is(std::ctype_base::space, start, end);
        v.emplace_back(start, next);
        start = ctype.scan_not(std::ctype_base::space, next, end);
    }
    return v;
}

class StringInput : public std::streambuf {
public:
    explicit StringInput(const std::string& text) {
        // setg requires a mutable pointer; reading through it does not modify text.
        auto* first = const_cast<char*>(text.data());
        setg(first, first, first + text.size());
    }
};

class TextOutput {
    std::string text_;
public:
    TextOutput& operator<<(std::string_view text) {
        if (text.size() > text_limit - text_.size()) throw Error("output exceeds 8 MiB");
        text_.append(text);
        return *this;
    }
    TextOutput& operator<<(char c) { return *this << std::string_view(&c, 1); }
    std::string take() { return std::move(text_); }
};

std::vector<Operand> operands(const std::vector<std::string>& t,std::size_t a,std::size_t b) {
    std::vector<Operand> r; for(;a<b;++a) r.push_back({t[a]}); return r;
}
Edge edge(const std::vector<std::string>& t,std::size_t a,std::size_t b) {
    require(a<b,"missing continuation"); return {t[a],operands(t,a+1,b)};
}
const Function* find_function(const Program& p,const std::string& n) {
    for(const auto& f:p.functions) if(f.name==n) return &f;
    return nullptr;
}
const External* find_external(const Program& p,const std::string& n) {
    for(const auto& e:p.externals) if(e.name==n) return &e;
    return nullptr;
}
Type scalar(bool b=false) { return Type::parse(b?"bool":"u32"); }
bool ordinary(const Type& t) { return t.usage==Usage::unrestricted; }
bool arith(const std::string& op) {
    static const std::set<std::string> ops={"add","sub","mul","and","or","xor","shl","shr","eq","lt","le","ne","gt","ge"};
    return ops.count(op)!=0;
}
bool cmp(const std::string& op) { return op=="eq"||op=="lt"||op=="le"||op=="ne"||op=="gt"||op=="ge"; }
std::uint32_t primitive(const std::string& op,const std::vector<std::uint32_t>& a) {
    if(op=="copy"||op=="acquire"||op=="release") return a.at(0);
    auto x=a.at(0), y=a.at(1);
    if(op=="add") return x+y;
    if(op=="sub") return x-y;
    if(op=="mul") return x*y;
    if(op=="and") return x&y;
    if(op=="or") return x|y;
    if(op=="xor") return x^y;
    if(op=="shl") return x<<(y&31);
    if(op=="shr") return x>>(y&31);
    if(op=="eq") return x==y;
    if(op=="ne") return x!=y;
    if(op=="lt") return x<y;
    if(op=="le") return x<=y;
    if(op=="gt") return x>y;
    if(op=="ge") return x>=y;
    throw Error("unknown primitive "+op);
}
void print_args(TextOutput& out,const std::vector<Operand>& a) { for(const auto& x:a) out<<' '<<x.text; }
void print_edge(TextOutput& out,const Edge& e) { out<<e.target; print_args(out,e.args); }
}
Type Type::parse(const std::string& s) {
    Type t; std::string n=s;
    if(n.rfind("lin:",0)==0) {t.usage=Usage::linear;n=n.substr(4);}
    else if(n.rfind("aff:",0)==0) {t.usage=Usage::affine;n=n.substr(4);}
    require(n=="u32"||n=="bool","unknown type "+s);
    t.storage=firestone::type::Type::atomic(firestone::type::Atomic::integer(n=="bool"?1:32));
    firestone::type::validate(t.storage); return t;
}
bool Type::boolean() const { return storage==firestone::type::Type::atomic(firestone::type::Atomic::integer(1)); }
std::string Type::str() const {
    firestone::type::validate(storage);
    require(storage==scalar().storage||boolean(),"unsupported storage type");
    require(usage==Usage::unrestricted||usage==Usage::linear||usage==Usage::affine,"invalid usage");
    return std::string(usage==Usage::linear?"lin:":usage==Usage::affine?"aff:":"")+(boolean()?"bool":"u32");
}
bool Operand::literal() const { return text=="true"||text=="false"||(!text.empty()&&text[0]>='0'&&text[0]<='9'); }
Type Operand::literal_type() const { number(); return scalar(text=="true"||text=="false"); }
std::uint32_t Operand::number() const {
    if(text=="true") return 1;
    if(text=="false") return 0;
    std::uint32_t v=0; auto r=std::from_chars(text.data(),text.data()+text.size(),v);
    require(!text.empty()&&r.ec==std::errc{}&&r.ptr==text.data()+text.size(),"invalid u32 literal "+text); return v;
}
Program deserialize(std::istream& in) {
    Program p; Function* f=nullptr; Join* j=nullptr; bool terminated=false, header=false;
    std::string line; std::size_t ln=0, remaining=text_limit;
    while(read_line(in,line,remaining)) {
        ++ln;
        auto t=tokens(line); if(t.empty()) continue;
        try {
            if(!header) {require(t==std::vector<std::string>{"sequent","1"},"expected sequent 1");header=true;continue;}
            if(t[0]=="extern") {
                require(!f&&t.size()>=6,"extern NAME RESULT C_SYMBOL PY_MODULE PY_SYMBOL [TYPE...]");
                External e{t[1],t[3],t[4],t[5],{},Type::parse(t[2])};
                for(std::size_t i=6;i<t.size();++i) e.args.push_back(Type::parse(t[i]));
                p.externals.push_back(std::move(e));
            } else if(t[0]=="func") {
                require(!f&&t.size()==3,"func NAME RESULT"); p.functions.push_back({t[1],Type::parse(t[2]),{}}); f=&p.functions.back();
            } else if(t[0]=="join") {
                require(f&&(!j||terminated)&&t.size()>=2,"join NAME [NAME:TYPE...]");
                f->joins.push_back({t[1],{},{},{}});j=&f->joins.back();terminated=false;
                for(std::size_t i=2;i<t.size();++i) j->params.push_back(binding(t[i]));
            } else if(t[0]=="end") {
                require(f&&j&&terminated&&t.size()==1,"unexpected end");f=nullptr;j=nullptr;
            } else {
                require(j&&!terminated,"expected open join");
                if(t[0]=="cut") {
                    require(t.size()>=4&&t[t.size()-2]=="->","cut OP [ARGS...] -> NAME:TYPE");
                    j->cuts.push_back({t[1],operands(t,2,t.size()-2),binding(t.back())});
                } else if(t[0]=="return") {
                    require(t.size()==2,"return VALUE");j->exit={Transfer::Kind::ret,{t[1]},{},{}}; terminated=true;
                } else if(t[0]=="jump") {
                    j->exit={Transfer::Kind::jump,{},edge(t,1,t.size()),{}};terminated=true;
                } else if(t[0]=="branch") {
                    auto bar=std::find(t.begin(),t.end(),"|");auto pos=std::size_t(bar-t.begin());
                    require(t.size()>=5&&pos>=3&&pos+1<t.size(),"branch CONDITION JOIN [ARGS...] | JOIN [ARGS...]");
                    j->exit={Transfer::Kind::branch,{t[1]},edge(t,2,pos),edge(t,pos+1,t.size())};terminated=true;
                } else throw Error("unknown statement "+t[0]);
            }
        } catch(const std::exception& e) {throw Error("line "+std::to_string(ln)+": "+e.what());}
    }
    require(header&&!f&&!in.bad()&&(!in.fail()||in.eof()),"incomplete input"); verify(p); return p;
}
Program parse(const std::string& s) {
    StringInput buffer(s);
    std::istream in(&buffer);
    return deserialize(in);
}
std::string serialize(const Program& p) {
    verify(p); TextOutput out; out<<"sequent 1\n";
    for(const auto& e:p.externals) {
        out<<"extern "<<e.name<<' '<<e.result.str()<<' '<<e.c_symbol<<' '<<e.python_module<<' '<<e.python_symbol;
        for(const auto& t:e.args) out<<' '<<t.str();
        out<<'\n';
    }
    for(const auto& f:p.functions) {
        out<<"func "<<f.name<<' '<<f.result.str()<<'\n';
        for(const auto& j:f.joins) {
            out<<"join "<<j.name;
            for(const auto& b:j.params) out<<' '<<b.name<<':'<<b.type.str();
            out<<'\n';
            for(const auto& c:j.cuts) {out<<"  cut "<<c.op;print_args(out,c.args);out<<" -> "<<c.into.name<<':'<<c.into.type.str()<<'\n';}
            const auto& t=j.exit;out<<"  ";
            if(t.kind==Transfer::Kind::ret) out<<"return "<<t.value.text;
            else if(t.kind==Transfer::Kind::jump) {out<<"jump ";print_edge(out,t.yes);}
            else {out<<"branch "<<t.value.text<<' ';print_edge(out,t.yes);out<<" | ";print_edge(out,t.no);}
            out<<'\n';
        }
        out<<"end\n";
    }
    return out.take();
}
static void verify_impl(const Program& p,TypeOracle* oracle) {
    auto compatible=[&](const Type& actual,const Type& expected,const std::string& msg){
        require(actual==expected,msg);if(oracle)oracle->compatible(actual,expected);
    };
    require(!p.functions.empty(),"program has no functions");
    std::set<std::string> symbols;
    std::map<std::string,const External*> externals;
    std::map<std::string,const Function*> functions;
    for(const auto& e:p.externals) {
        require(ident(e.name)&&ident(e.c_symbol)&&ident(e.python_symbol)&&module_name(e.python_module)&&symbols.insert(e.name).second,"invalid or duplicate external "+e.name);
        e.result.str();for(const auto& t:e.args)t.str();
        externals.emplace(e.name,&e);
    }
    for(const auto& f:p.functions) {
        require(ident(f.name)&&symbols.insert(f.name).second&&!f.joins.empty(),"invalid or duplicate function "+f.name);
        f.result.str();
        functions.emplace(f.name,&f);
    }
    for(const auto& f:p.functions) {
        std::map<std::string,const Join*> joins;
        for(const auto& j:f.joins) require(ident(j.name)&&joins.emplace(j.name,&j).second,"invalid or duplicate join "+j.name);
        for(const auto& j:f.joins) {
            using Env=std::map<std::string,Type>; Env env;std::set<std::string> names;
            auto add=[&](const Binding& b){b.type.str();require(ident(b.name)&&b.name!="true"&&b.name!="false"&&names.insert(b.name).second,"duplicate/invalid binding "+b.name);env.emplace(b.name,b.type);};
            auto get=[&](Env& e,const Operand& o){
                if(o.literal())return o.literal_type();
                auto i=e.find(o.text);require(i!=e.end(),"undefined or already consumed value "+f.name+"/"+j.name+"/"+o.text);
                auto t=i->second;if(!ordinary(t))e.erase(i);return t;
            };
            auto done=[&](const Env& e){for(const auto& kv:e)require(kv.second.usage!=Usage::linear,"unconsumed linear value "+kv.first+" in "+j.name);};
            for(const auto& b:j.params)add(b);
            for(const auto& c:j.cuts) {
                std::vector<Type> args; for(const auto& a:c.args)args.push_back(get(env,a));
                Type result;
                if(c.op=="copy") {require(args.size()==1,"copy requires one argument");result=args[0];}
                else if(c.op=="acquire") {require(args.size()==1&&ordinary(args[0]),"acquire requires unrestricted value");result=args[0];result.usage=c.into.type.usage;require(!ordinary(result),"acquire requires resource result");}
                else if(c.op=="release") {require(args.size()==1&&!ordinary(args[0]),"release requires resource");result=args[0];result.usage=Usage::unrestricted;}
                else if(arith(c.op)) {require(args==std::vector<Type>{scalar(),scalar()},"primitive "+c.op+" requires two unrestricted u32");result=scalar(cmp(c.op));}
                else if(c.op.rfind("call.",0)==0) {
                    auto n=c.op.substr(5);std::vector<Type> expected;
                    auto callee=functions.find(n);
                    auto ext=externals.find(n);
                    if(callee!=functions.end()){for(const auto& b:callee->second->joins[0].params)expected.push_back(b.type);result=callee->second->result;}
                    else if(ext!=externals.end()){expected=ext->second->args;result=ext->second->result;}
                    else throw Error("unknown callee "+n);
                    require(args.size()==expected.size(),"argument arity mismatch for "+n);
                    for(std::size_t k=0;k<args.size();++k)compatible(args[k],expected[k],"argument type mismatch for "+n);
                } else throw Error("unknown producer "+c.op);
                compatible(result,c.into.type,"cut type mismatch for "+c.into.name+": expected "+result.str());
                if(oracle&&c.op.rfind("call.",0)!=0)oracle->primitive(c.op,args,c.into.type);
                add(c.into);
            }
            auto check_edge=[&](Env e,const Edge& ed) {
                auto i=joins.find(ed.target);require(i!=joins.end(),"unknown continuation "+ed.target);
                const auto& params=i->second->params;require(ed.args.size()==params.size(),"continuation arity mismatch: "+ed.target);
                for(std::size_t k=0;k<params.size();++k)compatible(get(e,ed.args[k]),params[k].type,"continuation type mismatch: "+ed.target);
                done(e);
            };
            const auto& t=j.exit;
            auto empty_edge=[](const Edge& e){return e.target.empty()&&e.args.empty();};
            switch(t.kind) {
            case Transfer::Kind::ret:
                require(empty_edge(t.yes)&&empty_edge(t.no),"return has extraneous continuation");
                compatible(get(env,t.value),f.result,"return type mismatch in "+f.name);done(env);break;
            case Transfer::Kind::jump:
                require(t.value.text.empty()&&empty_edge(t.no),"jump has extraneous operands");
                check_edge(env,t.yes);break;
            case Transfer::Kind::branch:compatible(get(env,t.value),scalar(true),"branch requires unrestricted bool");check_edge(env,t.yes);check_edge(env,t.no);break;
            default:throw Error("invalid transfer");
            }
        }
    }
}
void verify(const Program& p){verify_impl(p,nullptr);}
void verify_with(const Program& p,TypeOracle& oracle){verify_impl(p,&oracle);}
bool effectful(const Cut& c) {return c.op.rfind("call.",0)==0||c.op=="acquire"||c.op=="release"||!ordinary(c.into.type);}
Facts analyze(const Program& p) {
    verify(p);Facts a;a.functions=p.functions.size();
    for(const auto& f:p.functions)for(const auto& j:f.joins){
        ++a.joins;auto b=[&](const Binding& x){a.linear+=x.type.usage==Usage::linear;a.affine+=x.type.usage==Usage::affine;};auto use=[&](const Operand& x){if(!x.literal())++a.uses[f.name+"/"+j.name+"/"+x.text];};
        for(const auto& x:j.params)b(x);
        for(const auto& c:j.cuts){++a.cuts;a.effects+=effectful(c);b(c.into);for(const auto& x:c.args)use(x);}
        const auto& t=j.exit;if(t.kind!=Transfer::Kind::jump)use(t.value);
        if(t.kind!=Transfer::Kind::ret){++a.edges;for(const auto& x:t.yes.args)use(x);}
        if(t.kind==Transfer::Kind::branch){++a.edges;for(const auto& x:t.no.args)use(x);}
    }return a;
}
std::string Facts::json() const {
    std::ostringstream o;o<<"{\"functions\":"<<functions<<",\"joins\":"<<joins<<",\"cuts\":"<<cuts<<",\"edges\":"<<edges<<",\"linear\":"<<linear<<",\"affine\":"<<affine<<",\"effects\":"<<effects<<",\"uses\":{";
    bool first=true;for(const auto& kv:uses){if(!first)o<<',';first=false;o<<'\"'<<kv.first<<"\":"<<kv.second;}o<<"}}";return o.str();
}
namespace {
void find_dominators(std::vector<JoinFlow>& joins) {
    struct Visit { std::size_t join; std::size_t next = 0; };
    std::vector<Visit> stack{{0}};
    std::vector<std::size_t> postorder;
    joins.front().reachable = true;
    while (!stack.empty()) {
        auto& current = stack.back();
        const auto& successors = joins[current.join].successors;
        if (current.next == successors.size()) {
            postorder.push_back(current.join);
            stack.pop_back();
            continue;
        }
        auto next = successors[current.next++];
        if (!joins[next].reachable) {
            joins[next].reachable = true;
            stack.push_back({next});
        }
    }

    // Intersect known dominator chains in reverse postorder. This stores one
    // parent per join, rather than a quadratic matrix of dominator sets.
    std::vector<std::size_t> rank(joins.size());
    for (std::size_t i = 0; i < postorder.size(); ++i) rank[postorder[i]] = i;
    std::vector<std::optional<std::size_t>> parents(joins.size());
    parents[0] = 0;
    auto intersect = [&](std::size_t a, std::size_t b) {
        while (a != b) {
            if (rank[a] < rank[b]) a = *parents[a];
            else b = *parents[b];
        }
        return a;
    };

    bool changed;
    do {
        changed = false;
        for (auto at = postorder.rbegin() + 1; at != postorder.rend(); ++at) {
            std::optional<std::size_t> parent;
            for (auto pred : joins[*at].predecessors) {
                if (!parents[pred]) continue;
                parent = parent ? intersect(*parent, pred) : pred;
            }
            if (parent != parents[*at]) {
                parents[*at] = parent;
                changed = true;
            }
        }
    } while (changed);
    for (std::size_t i = 1; i < joins.size(); ++i) joins[i].immediate_dominator = parents[i];
}
}

std::vector<FunctionFlow> analyze_control_flow(const Program& p) {
    verify(p);
    std::vector<FunctionFlow> functions;
    functions.reserve(p.functions.size());
    for (const auto& function : p.functions) {
        FunctionFlow flow{function.name, {}};
        flow.joins.reserve(function.joins.size());
        std::map<std::string_view, std::size_t> ids;
        for (const auto& join : function.joins) {
            ids.emplace(join.name, flow.joins.size());
            flow.joins.push_back({join.name, {}, {}, false, {}});
        }
        for (std::size_t from = 0; from < function.joins.size(); ++from) {
            const auto& transfer = function.joins[from].exit;
            auto add_edge = [&](const Edge& edge) {
                auto to = ids.at(edge.target);
                flow.joins[from].successors.push_back(to);
                flow.joins[to].predecessors.push_back(from);
            };
            if (transfer.kind != Transfer::Kind::ret) add_edge(transfer.yes);
            if (transfer.kind == Transfer::Kind::branch) add_edge(transfer.no);
        }
        find_dominators(flow.joins);
        functions.push_back(std::move(flow));
    }
    return functions;
}

bool rewrite(Program& p,const Rewrite& r) {verify(p);auto copy=p; if(!r(copy))return false;verify(copy);p=std::move(copy);return true;}
bool fold_constants(Program& p) {
    return rewrite(p,[](Program& q){
        bool changed=false;for(auto& f:q.functions)for(auto& j:f.joins){
            std::map<std::string,Operand> constants;
            auto sub=[&](Operand& a){auto i=constants.find(a.text);if(i!=constants.end()){a=i->second;changed=true;}};
            for(auto& c:j.cuts) {
                for(auto& a:c.args)sub(a);
                if(!effectful(c)&&ordinary(c.into.type)&&std::all_of(c.args.begin(),c.args.end(),[](const Operand& a){return a.literal();})) {
                    if(c.op=="copy"){constants[c.into.name]=c.args[0];}
                    else if(arith(c.op)){
                        std::vector<std::uint32_t> vals;for(const auto& a:c.args)vals.push_back(a.number());auto v=primitive(c.op,vals);
                        Operand a{c.into.type.boolean()?(v?"true":"false"):std::to_string(v)};
                        c.op="copy";c.args={a};constants[c.into.name]=a;changed=true;
                    }
                }
            }
            auto& t=j.exit;if(t.kind!=Transfer::Kind::jump)sub(t.value);
            for(auto& a:t.yes.args)sub(a);
            for(auto& a:t.no.args)sub(a);
            if(t.kind==Transfer::Kind::branch&&t.value.literal()){auto dest=t.value.number()?t.yes:t.no;t={Transfer::Kind::jump,{},std::move(dest),{}};changed=true;}
            // Eliminate unused pure bindings after propagation. Never discard an
            // effect or a resource introduction/consumption.
            std::set<std::string> live;
            auto mark=[&](const Operand& a){if(!a.literal())live.insert(a.text);};
            if(t.kind!=Transfer::Kind::jump)mark(t.value);
            for(const auto& a:t.yes.args)mark(a);
            for(const auto& a:t.no.args)mark(a);
            std::vector<Cut> kept;
            for(auto it=j.cuts.rbegin();it!=j.cuts.rend();++it){
                if(!effectful(*it)&&!live.count(it->into.name)){changed=true;continue;}
                for(const auto& a:it->args)mark(a);
                kept.push_back(*it);
            }
            std::reverse(kept.begin(),kept.end());j.cuts=std::move(kept);
        }return changed;
    });
}
std::uint32_t evaluate(const Program& p,const std::string& name,const std::vector<std::uint32_t>& args,std::size_t fuel,const std::function<std::uint32_t(const External&,const std::vector<std::uint32_t>&)>& foreign){
    verify(p);
    auto tick=[&]{require(fuel>0,"execution fuel exhausted");--fuel;};
    std::function<std::uint32_t(const Function&,std::vector<std::uint32_t>,unsigned)> run;
    run=[&](const Function& f,std::vector<std::uint32_t> vals,unsigned depth)->std::uint32_t{
        require(depth<512,"call depth exceeded");const Join* j=&f.joins[0];
        while(true){
            tick();require(vals.size()==j->params.size(),"execution arity mismatch");std::map<std::string,std::uint32_t> env;
            for(std::size_t i=0;i<vals.size();++i){require(!j->params[i].type.boolean()||vals[i]<=1,"invalid bool argument");env[j->params[i].name]=vals[i];}
            auto val=[&](const Operand& a){return a.literal()?a.number():env.at(a.text);};
            auto list=[&](const std::vector<Operand>& a){std::vector<std::uint32_t> v;for(const auto& x:a)v.push_back(val(x));return v;};
            for(const auto& c:j->cuts){tick();auto a=list(c.args);std::uint32_t v;
                if(c.op.rfind("call.",0)==0){auto n=c.op.substr(5);if(auto g=find_function(p,n))v=run(*g,std::move(a),depth+1);
                    else {require(bool(foreign),"external has no interpreter binding: "+n);v=foreign(*find_external(p,n),a);}}
                else v=primitive(c.op,a);
                require(!c.into.type.boolean()||v<=1,"external returned invalid bool");env[c.into.name]=v;
            }
            const auto& t=j->exit;if(t.kind==Transfer::Kind::ret)return val(t.value);
            const auto& e=t.kind==Transfer::Kind::jump||val(t.value)?t.yes:t.no;vals=list(e.args);
            for(const auto& next:f.joins)if(next.name==e.target){j=&next;break;}
        }
    };
    auto f=find_function(p,name);require(f!=nullptr,"unknown function "+name);return run(*f,args,0);
}
MemoryLayout layout(const Type& t) {t.str();auto l=firestone::type::layout(t.storage);return {l.size,l.alignment};}
std::uint64_t Memory::allocate(std::size_t n){require(n<=limit_-used_&&next_!=0&&regions_.size()<65536,"allocation limit");auto id=next_++;regions_.emplace(id,std::vector<unsigned char>(n));used_+=n;return id;}
void Memory::release(std::uint64_t id){auto it=regions_.find(id);require(it!=regions_.end(),"invalid region");used_-=it->second.size();regions_.erase(it);}
void Memory::write(std::uint64_t id,std::size_t off,const std::vector<unsigned char>& data){auto it=regions_.find(id);require(it!=regions_.end(),"invalid region");auto& r=it->second;require(off<=r.size()&&data.size()<=r.size()-off,"out of bounds write");std::copy(data.begin(),data.end(),r.begin()+off);}
std::vector<unsigned char> Memory::read(std::uint64_t id,std::size_t off,std::size_t n) const{auto it=regions_.find(id);require(it!=regions_.end(),"invalid region");const auto& r=it->second;require(off<=r.size()&&n<=r.size()-off,"out of bounds read");return {r.begin()+off,r.begin()+off+n};}
}
