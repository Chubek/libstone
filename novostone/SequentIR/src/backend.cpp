#include "sequentir/ir.hpp"
#include "worker2_verify.hpp"
#include <algorithm>
#include <set>
#include <sstream>
namespace sequentir {
namespace {
using Deps=std::vector<std::set<std::size_t>>;
Deps deps(const Join& j) {
    Deps d(j.cuts.size());std::map<std::string,std::size_t> def;std::optional<std::size_t> barrier;
    for(std::size_t i=0;i<j.cuts.size();++i) {
        const auto& c=j.cuts[i];for(const auto& a:c.args)if(auto k=def.find(a.text);k!=def.end())d[i].insert(k->second);
        if(effectful(c)){if(barrier)d[i].insert(*barrier);barrier=i;}
        def[c.into.name]=i;
    }return d;
}
class SourceTarget final:public Target {
    std::string name_;
public:
    explicit SourceTarget(std::string n):name_(std::move(n)){}
    std::string name()const override{return name_;}
    unsigned latency(const Cut& c)const override {return c.op=="mul"?(name_=="c"?3:2):c.op.rfind("call.",0)==0?8:1;}
    std::string select(const Cut& c)const override {
        static const std::map<std::string,std::string> ops={{"add","+"},{"sub","-"},{"mul","*"},{"and","&"},{"or","|"},{"xor","^"},{"shl","<<"},{"shr",">>"},{"eq","=="},{"ne","!="},{"lt","<"},{"le","<="},{"gt",">"},{"ge",">="}};
        auto i=ops.find(c.op);return i==ops.end()?c.op:i->second;
    }
};
class SourceBackend final:public Backend {
    bool py_;
public:
    explicit SourceBackend(bool py):py_(py){}
    std::string emit(const Program& p,const Target&,const Schedule& s)const override {
        worker2::verify_allocated_schedule(p,s);
        std::ostringstream o;
        auto name=[](const std::string& n){return "seq_"+n;};
        auto label=[](const std::string& n){return "join_"+n;};
        std::string prefix="seq_local_";
        std::set<std::string> globals;
        for(const auto& f:p.functions)globals.insert(name(f.name));
        if(py_)for(const auto& e:p.externals)globals.insert(name(e.name));
        if(!py_) {
            static const std::set<std::string> keywords={
                "auto","break","case","char","const","continue","default","do",
                "double","else","enum","extern","float","for","goto","if","int",
                "long","register","return","short","signed","sizeof","static",
                "struct","switch","typedef","union","unsigned","void","volatile","while"
            };
            static const std::set<std::string> predefined_macros={
                "__DATE__","__FILE__","__LINE__","__STDC__","__TIME__"
            };
            std::map<std::string,std::size_t> extern_arities;
            for(const auto& e:p.externals) {
                if(keywords.count(e.c_symbol))throw Error("C external symbol is a keyword: "+e.c_symbol);
                // Later C standards and implementations define additional
                // __STDC_* macros, including optional feature-test macros.
                // The entire prefix is reserved by the C implementation.
                if(predefined_macros.count(e.c_symbol)||e.c_symbol.rfind("__STDC_",0)==0)
                    throw Error("C external symbol is a predefined macro or reserved macro name: "+e.c_symbol);
                if(globals.count(e.c_symbol))throw Error("C external symbol collides with generated function: "+e.c_symbol);
                auto inserted=extern_arities.emplace(e.c_symbol,e.args.size());
                if(!inserted.second&&inserted.first->second!=e.args.size())
                    throw Error("conflicting C external declarations: "+e.c_symbol);
            }
            for(const auto& e:p.externals)globals.insert(e.c_symbol);
        }
        // Locals and parameters must not hide any callable global symbol.
        for(;;) {
            bool conflict=false;
            for(const auto& n:globals)if(n.rfind(prefix,0)==0){conflict=true;break;}
            if(!conflict)break;
            prefix+="x";
        }
        auto local=[&](std::size_t id){return prefix+"v"+std::to_string(id);};
        auto arg=[&](std::size_t id){return prefix+"arg"+std::to_string(id);};
        auto next=[&](std::size_t id){return prefix+"next"+std::to_string(id);};
        auto ctype=[](const Type&){return "unsigned long";};
        if(py_)o<<"# SequentIR v1 (Python 3)\nimport importlib as _seq_import\n";
        else o<<"/* SequentIR v1 (ANSI C89); unsigned long >= 32 bits */\n";
        for(const auto& e:p.externals) {
            if(py_)o<<name(e.name)<<" = getattr(_seq_import.import_module('"<<e.python_module<<"'), '"<<e.python_symbol<<"')\n";
            else {
                o<<"extern "<<ctype(e.result)<<' '<<e.c_symbol<<'(';
                if(e.args.empty())o<<"void";
                for(std::size_t i=0;i<e.args.size();++i){if(i)o<<", ";o<<ctype(e.args[i]);}
                o<<");\n";
            }
        }
        auto signature=[&](const Function& f,bool declaration) {
            if(py_)o<<"def ";else o<<ctype(f.result)<<' ';
            o<<name(f.name)<<'(';
            if(!py_&&f.joins[0].params.empty())o<<"void";
            for(std::size_t i=0;i<f.joins[0].params.size();++i){if(i)o<<", ";if(!py_)o<<"unsigned long ";o<<arg(i);}
            o<<')';if(declaration)o<<";\n";else o<<(py_?":\n":" {\n");
        };
        if(!py_)for(const auto& f:p.functions)signature(f,true);
        for(const auto& f:p.functions) {
            signature(f,false);
            std::size_t slots=0,arity=0;
            for(const auto& j:f.joins){slots=std::max(slots,s.at(f.name).at(j.name).slot_count);arity=std::max(arity,j.params.size());}
            if(!py_){
                for(std::size_t i=0;i<slots;++i)o<<"    unsigned long "<<local(i)<<";\n";
                for(std::size_t i=0;i<arity;++i)o<<"    unsigned long "<<next(i)<<";\n";
                // Mark labels and staging temporaries as used even for a single join.
                for(std::size_t i=0;i<arity;++i)o<<"    "<<next(i)<<" = 0UL; (void)"<<next(i)<<";\n";
            }
            const auto& initial=s.at(f.name).at(f.joins[0].name);
            for(std::size_t i=0;i<f.joins[0].params.size();++i){
                o<<"    "<<local(initial.slots.at(f.joins[0].params[i].name))<<" = "<<arg(i)<<" & "<<(f.joins[0].params[i].type.boolean()?"1":"4294967295")<<(py_?"\n":"UL;\n");
            }
            if(py_)o<<"    pc = '"<<f.joins[0].name<<"'\n    while True:\n";
            else o<<"    goto "<<label(f.joins[0].name)<<";\n";
            for(const auto& j:f.joins){
                const auto& sj=s.at(f.name).at(j.name);
                if(py_)o<<"        if pc == '"<<j.name<<"':\n";else o<<label(j.name)<<":\n";
                const std::string indent=py_?"            ":"    ";
                auto expr=[&](const Operand& a){return a.literal()?std::to_string(a.number())+(py_?"":"UL"):local(sj.slots.at(a.text));};
                auto statement=[&](const std::string& pad,const std::string& str){o<<pad<<str<<(py_?"\n":";\n");};
                for(auto i:sj.order) {
                    const auto& c=j.cuts[i];const auto& op=sj.selected.at(i);std::string value;
                    if(c.op=="copy"||c.op=="acquire"||c.op=="release")value=expr(c.args[0]);
                    else if(c.op.rfind("call.",0)==0){
                        auto n=c.op.substr(5);std::string symbol=name(n);
                        if(!py_)for(const auto& e:p.externals)if(e.name==n)symbol=e.c_symbol;
                        value=symbol+"(";for(std::size_t k=0;k<c.args.size();++k){if(k)value+=", ";value+=expr(c.args[k]);}value+=")";
                    }else {
                        auto b=expr(c.args[1]);if(c.op=="shl"||c.op=="shr")b="("+b+" & "+(py_?"31":"31UL")+")";
                        value="("+expr(c.args[0])+" "+op+" "+b+")";
                    }
                    if(c.into.type.boolean())value=py_?"int(bool("+value+"))":"("+value+" != 0UL)";
                    else value="("+value+" & "+(py_?"4294967295":"4294967295UL")+")";
                    statement(indent,local(sj.slots.at(c.into.name))+" = "+value);
                }
                auto move=[&](const Edge& e,const std::string& pad){
                    const auto& dest=s.at(f.name).at(e.target);const Join* jj=nullptr;for(const auto& x:f.joins)if(x.name==e.target)jj=&x;
                    for(std::size_t k=0;k<e.args.size();++k)statement(pad,next(k)+" = "+expr(e.args[k]));
                    for(std::size_t k=0;k<e.args.size();++k)statement(pad,local(dest.slots.at(jj->params[k].name))+" = "+next(k));
                    if(py_){statement(pad,"pc = '"+e.target+"'");statement(pad,"continue");}else statement(pad,"goto "+label(e.target));
                };
                const auto& t=j.exit;
                if(t.kind==Transfer::Kind::ret)statement(indent,"return "+expr(t.value));
                else if(t.kind==Transfer::Kind::jump)move(t.yes,indent);
                else {
                    o<<indent<<"if ("<<expr(t.value)<<")"<<(py_?":\n":" {\n");move(t.yes,indent+"    ");
                    o<<indent<<(py_?"else:\n":"} else {\n");move(t.no,indent+"    ");if(!py_)o<<indent<<"}\n";
                }
            }
            if(py_)o<<"        raise RuntimeError('invalid continuation')\n";else o<<"}\n";
            o<<'\n';
        }
        return o.str();
    }
};
}
std::unique_ptr<Target> target(const std::string& n){if(n=="c"||n=="python")return std::make_unique<SourceTarget>(n);throw Error("unknown target "+n);}
std::unique_ptr<Backend> backend(const std::string& n){if(n=="c"||n=="python")return std::make_unique<SourceBackend>(n=="python");throw Error("unknown backend "+n);}
Schedule schedule(const Program& p,const Target& t){
    verify(p);Schedule s;
    for(const auto& f:p.functions)for(const auto& j:f.joins){
        auto d=deps(j);auto& result=s[f.name][j.name];std::vector<std::uint64_t> critical(d.size());
        for(std::size_t i=d.size();i>0;--i){auto k=i-1;critical[k]+=std::max(1u,t.latency(j.cuts[k]));for(auto pred:d[k])critical[pred]=std::max(critical[pred],critical[k]);}
        std::set<std::size_t> done;
        while(done.size()<d.size()){
            std::optional<std::size_t> best;
            for(std::size_t i=0;i<d.size();++i)if(!done.count(i)&&std::includes(done.begin(),done.end(),d[i].begin(),d[i].end())&&(!best||critical[i]>critical[*best]))best=i;
            if(!best)throw Error("cyclic cut dependencies");
            result.order.push_back(*best);done.insert(*best);
        }
    }return s;
}
void verify_schedule(const Program& p,const Schedule& s){
    verify(p);
    for(const auto& f:p.functions){
        const auto function=s.find(f.name);
        if(function==s.end())throw Error("missing schedule for function "+f.name);
        for(const auto& j:f.joins){
            const auto join=function->second.find(j.name);
            if(join==function->second.end())throw Error("missing schedule for join "+f.name+"/"+j.name);
            const auto& order=join->second.order;auto d=deps(j);std::set<std::size_t> done;
            if(order.size()!=d.size())throw Error("invalid schedule size");
            for(auto i:order){if(i>=d.size()||done.count(i)||!std::includes(done.begin(),done.end(),d[i].begin(),d[i].end()))throw Error("invalid schedule dependency");done.insert(i);}
        }
    }
}
void Backend::select(const Program& p,const Target& t,Schedule& s)const{
    verify_schedule(p,s);
    for(const auto& f:p.functions)for(const auto& j:f.joins){
        auto& selected=s.at(f.name).at(j.name).selected;
        selected.clear();for(const auto& c:j.cuts)selected.push_back(t.select(c));
    }
}
void Backend::allocate(const Program& p,Schedule& s)const{
    verify_schedule(p,s);
    for(const auto& f:p.functions)for(const auto& j:f.joins){
        auto& sj=s.at(f.name).at(j.name);sj.slots.clear();sj.slot_count=0;
        std::map<std::string,std::size_t> last;auto use=[&](const Operand& a,std::size_t i){if(!a.literal())last[a.text]=i;};
        for(std::size_t i=0;i<sj.order.size();++i)for(const auto& a:j.cuts[sj.order[i]].args)use(a,i+1);
        auto end=sj.order.size()+1;const auto& t=j.exit;if(t.kind!=Transfer::Kind::jump)use(t.value,end);
        for(const auto& a:t.yes.args)use(a,end);
        for(const auto& a:t.no.args)use(a,end);
        std::map<std::string,std::size_t> live;
        auto assign=[&](const std::string& n){std::set<std::size_t> used;for(const auto& kv:live)used.insert(kv.second);std::size_t slot=0;while(used.count(slot))++slot;sj.slots[n]=slot;live[n]=slot;sj.slot_count=std::max(sj.slot_count,slot+1);};
        // Every incoming parameter needs a distinct slot for parallel transfers.
        for(const auto& b:j.params)assign(b.name);
        for(std::size_t i=0;i<sj.order.size();++i){
            for(auto it=live.begin();it!=live.end();)if(last[it->first]<=i+1)it=live.erase(it);else ++it;
            assign(j.cuts[sj.order[i]].into.name);
        }
    }
}
std::string compile(const Program& p,const Target& t,const Backend& b){auto s=schedule(p,t);b.schedule(p,t,s);verify_schedule(p,s);b.select(p,t,s);b.allocate(p,s);return b.emit(p,t,s);}
void Registry::analysis(std::string n,Analysis a){if(!a||!analyses_.emplace(std::move(n),std::move(a)).second)throw Error("invalid or duplicate analysis");}
void Registry::transformation(std::string n,Rewrite r){if(!r||!rewrites_.emplace(std::move(n),std::move(r)).second)throw Error("invalid or duplicate rewrite");}
void Registry::add_target(std::shared_ptr<Target> t){if(!t)throw Error("null target");auto n=t->name();if(!targets_.emplace(n,std::move(t)).second)throw Error("duplicate target");}
void Registry::add_backend(std::string n,std::shared_ptr<Backend> b){if(!b||!backends_.emplace(std::move(n),std::move(b)).second)throw Error("invalid or duplicate backend");}
std::string Registry::analyze(const std::string& n,const Program& p)const{verify(p);return analyses_.at(n)(p);}
bool Registry::transform(const std::string& n,Program& p)const{return rewrite(p,rewrites_.at(n));}
std::string Registry::compile(const std::string& t,const std::string& b,const Program& p)const{return sequentir::compile(p,*targets_.at(t),*backends_.at(b));}
}
