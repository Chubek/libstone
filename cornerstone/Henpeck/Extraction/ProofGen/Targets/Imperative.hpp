#pragma once
#include "../IR.hpp"

namespace Henpeck::proofgen {
namespace imperative_detail {
inline std::string mangle(std::string_view s){
    const char* hex="0123456789abcdef";std::string r;
    for(unsigned char c:s){r+=hex[c>>4];r+=hex[c&15];}return r;
}
inline std::string fn(std::string_view s){return "hp_f_"+mangle(s);}
// All IR symbols are ASCII validated before emission. Escaping is retained
// here to ensure generated source never treats a symbol as source syntax.
inline std::string quote(std::string_view s){
    std::string r="\"";for(char c:s){if(c=='\\'||c=='\"')r+='\\';r+=c;}return r+'\"';
}
inline std::string join(const std::vector<std::string>& s,std::string_view sep=", "){
    std::string r;for(std::size_t i=0;i<s.size();++i){if(i)r+=sep;r+=s[i];}return r;
}
inline std::string py_tuple(const std::vector<std::string>& xs){return "("+join(xs)+(xs.size()==1?",":"")+")";}
inline std::string py_type(const Type& t,std::size_t depth=0){
    bounded(depth<=80,"Python type syntax depth limit");
    std::vector<std::string> xs{quote(type_name(t.kind))};if(t.kind==Ty::Data)xs.push_back(quote(t.name));
    for(auto& child:t.args)xs.push_back(py_type(child,depth+1));
    return py_tuple(xs);
}
inline std::string cpp_type(const Type& t){
    std::vector<std::string> xs;for(auto& a:t.args)xs.push_back(cpp_type(a));
    return "hp::Type{"+quote(type_name(t.kind))+", "+quote(t.name)+", {"+join(xs)+"}}";
}
using Env=std::map<std::string,std::string,std::less<>>;
class Code {
    std::string source_;
    std::size_t bytes_,max_indent_,depth_{},ids_{};
public:
    Code(Limits limits,std::size_t max_indent):bytes_(limits.bytes),max_indent_(max_indent){}
    void line(std::string_view l){raw(std::string(depth_*4,' '));raw(l);raw("\n");}
    void in(){bounded(depth_<max_indent_,"generated source indentation limit");++depth_;}
    void out(){--depth_;}
    void raw(std::string_view x){
        bounded(x.size()<=bytes_-source_.size(),"generated source byte limit");source_.append(x);
    }
    std::string temp(){return "hp_v"+std::to_string(ids_++);}
    std::string take(){return std::move(source_);}
};
inline constexpr const char* python_runtime=R"PY(# Henpeck ProofGen - canonical Python exact computational profile.
# Runtime values: None; bool; int; pair tuple; (datatype, constructor, fields tuple).
# Closures are generated callables with an explicit signature and budget.
class HPResourceLimit(RuntimeError):
    pass
class _HPBudget:
    def __init__(self, fuel, bits):
        if type(fuel) is not int or fuel < 0 or type(bits) is not int or bits < 64 or bits > 1048576:
            raise ValueError("invalid resource limits")
        self.fuel, self.bits, self.depth = fuel, bits, 0
    def tick(self):
        if self.fuel == 0:
            raise HPResourceLimit("ProofGen execution budget exhausted")
        self.fuel -= 1
    def num(self, x):
        if x.bit_length() > self.bits:
            raise HPResourceLimit("ProofGen integer bit limit")
        return x
    def product(self, x, y):
        if x and y and x.bit_length() + y.bit_length() - 1 > self.bits:
            raise HPResourceLimit("ProofGen integer bit limit")
        return x * y

def _hp_frame(code):
    def invoke(b, *args):
        if b.depth == 128:
            raise HPResourceLimit("ProofGen call depth limit")
        b.depth += 1
        try:
            return code(b, *args)
        finally:
            b.depth -= 1
    return invoke

class _HPClosure:
    def __init__(self, typ, code):
        self.typ, self.code = typ, code
_HP_MASK = (1 << 64) - 1

def _hp_decimal(b, s):
    neg = s[0] == '-'
    digits = s[1:] if neg else s
    x = 0
    for i in range(0, len(digits), 9):
        chunk = digits[i:i+9]
        b.tick()
        x = b.num(x * (10 ** len(chunk)) + int(chunk))
    return -x if neg else x

def _hp_arity(xs, n):
    if len(xs) != n:
        raise ValueError("ProofGen argument arity mismatch")

def _hp_guard(b, t, v, depth=0):
    b.tick()
    if depth > 256:
        raise HPResourceLimit("ProofGen value depth limit")
    k = t[0]
    if k == 'Unit' and v is None:
        return
    if k == 'Bool' and type(v) is bool:
        return
    if k in ('Nat', 'Int', 'BV64') and type(v) is int:
        if (k == 'Int' or v >= 0) and (k != 'BV64' or v <= _HP_MASK):
            b.num(v)
            return
    if k == 'Pair' and type(v) is tuple and len(v) == 2:
        _hp_guard(b, t[1], v[0], depth+1)
        _hp_guard(b, t[2], v[1], depth+1)
        return
    if k == 'Data' and type(v) is tuple and len(v) == 3 and type(v[0]) is str and v[0] == t[1] and type(v[1]) is str and type(v[2]) is tuple:
        fields = _HP_SCHEMAS[t[1]].get(v[1])
        if fields is not None and len(fields) == len(v[2]):
            for ft, fv in zip(fields, v[2]):
                _hp_guard(b, ft, fv, depth+1)
            return
    if k == 'Function' and type(v) is _HPClosure and v.typ == t:
        return
    raise ValueError("ProofGen value/type mismatch: " + str(t))

def _hp_prim(b, op, kind, a):
    b.tick()
    x = a[0]
    y = a[1] if len(a) > 1 else None
    if op == 'not': return not x
    if op == 'and': return x and y
    if op == 'or': return x or y
    if op == 'imp': return (not x) or y
    if op == 'eq': return x == y
    if op == 'lt': return x < y
    if op == 'le': return x <= y
    if op == 'succ': r = x + 1
    elif op == 'neg': r = -x
    elif op == 'bitnot': r = ~x
    elif op == 'add': r = x + y
    elif op == 'sub': r = max(0, x-y) if kind == 'Nat' else x-y
    elif op == 'mul': r = x*y if kind == 'BV64' else b.product(x,y)
    elif op == 'bitand': r = x & y
    elif op == 'bitor': r = x | y
    elif op == 'xor': r = x ^ y
    elif op == 'shl': r = 0 if y >= 64 else x << y
    elif op == 'shr': r = 0 if y >= 64 else x >> y
    else: raise ValueError("unknown ProofGen primitive")
    return b.num(r & _HP_MASK if kind == 'BV64' else r)

def _hp_apply(b, closure, args):
    b.tick()
    if type(closure) is not _HPClosure:
        raise ValueError("expected a generated ProofGen closure")
    t = closure.typ
    _hp_arity(args, len(t)-2)
    for a, ta in zip(args, t[1:-1]):
        _hp_guard(b, ta, a)
    out = closure.code(b, *args)
    _hp_guard(b, t[-1], out)
    return out

def hp_apply(closure, *args, fuel=2000000, bits=4096):
    return _hp_apply(_HPBudget(fuel, bits), closure, args)

def _hp_natrec(b, n, acc, step):
    i = 0
    while i < n:
        b.tick()
        acc = _hp_apply(b, step, (i, acc))
        i += 1
    return acc

def _hp_match(b, value, branches):
    b.tick()
    return branches[value[1]](b, *value[2])

@_hp_frame
def _hp_fold(b, value, branches, rec_fields):
    b.tick()
    fields = value[2]
    results = tuple(_hp_fold(b, fields[i], branches, rec_fields) for i in rec_fields[value[1]])
    return branches[value[1]](b, *(fields + results))

)PY";
inline constexpr const char* python_group_runtime=R"PY(
@_hp_frame
def _hp_group_ih(b, value, typ, path, branches):
    b.tick()
    if not path:
        return _hp_group(b, value, branches)
    if path[0] < 2:
        return _hp_group_ih(b, value[path[0]], typ, path[1:], branches)
    @_hp_frame
    def apply(b, *args):
        return _hp_group_ih(b, _hp_apply(b, value, args), typ[-1], path[1:], branches)
    return _HPClosure(typ, apply)

@_hp_frame
def _hp_group(b, value, branches):
    b.tick()
    method, paths = branches[value[0]][value[1]]
    fields = value[2]
    results = tuple(_hp_group_ih(b, fields[i], typ, path, branches) for i, typ, path in paths)
    return method(b, *(fields + results))

)PY";
class PythonEmitter {
    const Program& p_;Code c_;
    std::string bind(std::string expr){auto v=c_.temp();c_.line(v+" = "+expr);return v;}
    std::string lambda(const Expr& body,const std::vector<std::string>& names,Env env){
        auto f=c_.temp();std::vector<std::string> args{"b"};
        for(auto& x:names){auto v=c_.temp();env[x]=v;args.push_back(v);}
        c_.line("@_hp_frame");c_.line("def "+f+"("+join(args)+"):");c_.in();auto v=emit(body,env);c_.line("return "+v);c_.out();return f;
    }
    std::string emit(const Expr& e,Env env){
        c_.line("b.tick()");
        auto kids=[&](){std::vector<std::string> args;for(auto& x:e.kids)args.push_back(emit(x,env));return args;};
        switch(e.op){
        case Op::Unit:return bind("None");
        case Op::Bool:return bind(e.text=="true"?"True":"False");
        case Op::Number:return bind("_hp_decimal(b, "+quote(e.text)+")");
        case Op::Var:return env.at(e.text);
        case Op::Let:{auto x=emit(e.kids[0],env);env[e.text]=x;return emit(e.kids[1],env);}
        case Op::Lambda:{auto f=lambda(e.kids[0],e.names,env);return bind("_HPClosure("+py_type(e.type)+", "+f+")");}
        case Op::Apply:{auto xs=kids();auto f=xs.front();xs.erase(xs.begin());return bind("_hp_apply(b, "+f+", "+py_tuple(xs)+")");}
        case Op::Call:{auto xs=kids();xs.insert(xs.begin(),"b");return bind(fn(e.text)+"("+join(xs)+")");}
        case Op::Pair:return bind(py_tuple(kids()));
        case Op::First:case Op::Second:return bind(emit(e.kids[0],env)+"["+(e.op==Op::First?"0":"1")+"]");
        case Op::If:{auto cond=emit(e.kids[0],env),r=c_.temp();c_.line("if "+cond+":");c_.in();auto a=emit(e.kids[1],env);c_.line(r+" = "+a);c_.out();c_.line("else:");c_.in();auto b=emit(e.kids[2],env);c_.line(r+" = "+b);c_.out();return r;}
        case Op::Prim:{auto xs=kids();return bind("_hp_prim(b, "+quote(e.text)+", "+quote(type_name(e.type.kind))+", "+py_tuple(xs)+")");}
        case Op::NatRec:{auto xs=kids();return bind("_hp_natrec(b, "+join(xs)+")");}
        case Op::Construct:{auto xs=kids();return bind(py_tuple({quote(e.type.name),quote(e.text),py_tuple(xs)}));}
        case Op::Match:case Op::Fold:{
            auto v=emit(e.kids[0],env);auto& dt=datatype(p_,e.kids[0].type.name);std::vector<std::string> branches,rec;
            for(std::size_t i=0;i<dt.constructors.size();++i){auto& b=e.kids[i+1];auto f=lambda(b.kids[0],b.names,env);branches.push_back(quote(b.text)+": "+f);
                std::vector<std::string> ids;auto& fields=dt.constructors[i].fields;for(std::size_t j=0;j<fields.size();++j)if(fields[j]==e.kids[0].type)ids.push_back(std::to_string(j));rec.push_back(quote(b.text)+": "+py_tuple(ids));}
            auto bs="{"+join(branches)+"}";return bind(e.op==Op::Match?"_hp_match(b, "+v+", "+bs+")":"_hp_fold(b, "+v+", "+bs+", {"+join(rec)+"})");}
        case Op::GroupFold:{
            auto v=emit(e.kids[0],env);auto results=fold_results(e);Budget budget;std::vector<std::string> groups;
            for(std::size_t i=1;i<e.kids.size();++i){const auto& g=e.kids[i];const auto& d=datatype(p_,g.text);std::vector<std::string> methods;
                for(std::size_t j=0;j<g.kids.size();++j){const auto& m=g.kids[j];auto f=lambda(m.kids[0],m.names,env);std::vector<std::string> hs;
                    for(std::size_t k=0;k<d.constructors[j].fields.size();++k)for(const auto& h:fold_hypotheses(d.constructors[j].fields[k],results,budget)){
                        std::vector<std::string> path;for(auto step:h.path)path.push_back(std::to_string(step));
                        hs.push_back(py_tuple({std::to_string(k),py_type(h.type),py_tuple(path)}));}
                    methods.push_back(quote(m.text)+": "+py_tuple({f,py_tuple(hs)}));}
                groups.push_back(quote(g.text)+": {"+join(methods)+"}");}
            return bind("_hp_group(b, "+v+", {"+join(groups)+"})");}
        default:throw Error("unsupported Python expression");
        }
    }
public:
    PythonEmitter(const Program& p,Limits limits):p_(p),c_(limits,80){}
    std::string run(){
        c_.raw(python_runtime);if(has_group_fold(p_))c_.raw(python_group_runtime);c_.line("_HP_SCHEMAS = {");c_.in();for(auto& d:p_.data){c_.line(quote(d.name)+": {");c_.in();for(auto& k:d.constructors){std::vector<std::string> fields;for(auto& t:k.fields)fields.push_back(py_type(t));c_.line(quote(k.name)+": "+py_tuple(fields)+",");}c_.out();c_.line("},");}c_.out();c_.line("}");
        for(auto& f:p_.functions){Env env;std::vector<std::string> args{"b"};for(auto& p:f.params){auto v=c_.temp();env[p.name]=v;args.push_back(v);}c_.line("@_hp_frame");c_.line("def "+fn(f.name)+"("+join(args)+"):");c_.in();auto r=emit(f.body,env);c_.line("return "+r);c_.out();c_.line("");}
        auto& f=entry(p_);c_.line("def hp_entry(*args, fuel=2000000, bits=4096):");c_.in();c_.line("b = _HPBudget(fuel, bits)");c_.line("_hp_arity(args, "+std::to_string(f.params.size())+")");
        for(std::size_t i=0;i<f.params.size();++i)c_.line("_hp_guard(b, "+py_type(f.params[i].type)+", args["+std::to_string(i)+"])");
        c_.line("out = "+fn(f.name)+"(b, *args)");c_.line("_hp_guard(b, "+py_type(f.result)+", out)");c_.line("return out");c_.out();return c_.take();
    }
};
inline constexpr const char* cpp_runtime=R"CPP(// Henpeck ProofGen - canonical C++17 exact computational profile.
#include <libbignum/BigInt.hpp>
#include <climits>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
static_assert(CHAR_BIT == 8 && UINT_MAX <= UINT64_MAX && INT_MAX < UINT64_MAX, "ProofGen BV64 ABI");
namespace hp {
using Int=firestone::bignum::BigInt;
struct Type {
    std::string kind,name;
    std::vector<Type> args;
    bool operator==(const Type& t) const {return kind==t.kind&&name==t.name&&args==t.args;}
};
struct Value;
using Vec=std::vector<Value>;
struct Context {
    std::size_t fuel,bits,depth=0;
    Context(std::size_t f,std::size_t n):fuel(f),bits(n){
        if(n<64||n>1048576)throw std::invalid_argument("ProofGen invalid bit limit");
    }
    void tick(){if(!fuel)throw std::runtime_error("ProofGen fuel exhausted");--fuel;}
    void check_num(const Int& x)const{if(x.bit_length()>bits)throw std::runtime_error("ProofGen integer bit limit");}
};
class Frame {
    Context& context_;
public:
    explicit Frame(Context& b):context_(b) {
        if(b.depth==128)throw std::runtime_error("ProofGen call depth limit");
        ++b.depth;
    }
    Frame(const Frame&)=delete;
    Frame& operator=(const Frame&)=delete;
    ~Frame(){--context_.depth;}
};
using Code=std::function<Value(Context&,const Vec&)>;
struct Closure {Type type;Code code;};
struct Value {
    enum class K {Unit,Bool,Number,Pair,Data,Function};
    K kind=K::Unit;
    bool flag=false;
    Int num{};
    std::string datatype,ctor;
    std::shared_ptr<const Vec> fields;
    std::shared_ptr<const Closure> callable;
    static Value unit(){return {};}
    static Value boolean(bool x){Value v;v.kind=K::Bool;v.flag=x;return v;}
    static Value integer(Int x){Value v;v.kind=K::Number;v.num=std::move(x);return v;}
    static Value pair(Value x,Value y){Value v;v.kind=K::Pair;v.fields=std::make_shared<const Vec>(Vec{std::move(x),std::move(y)});return v;}
    static Value data(std::string d,std::string c,Vec xs){Value v;v.kind=K::Data;v.datatype=std::move(d);v.ctor=std::move(c);v.fields=std::make_shared<const Vec>(std::move(xs));return v;}
    static Value function(Type t,Code f){Value v;v.kind=K::Function;v.callable=std::make_shared<const Closure>(Closure{std::move(t),std::move(f)});return v;}
};
using Schema=std::map<std::string,std::map<std::string,std::vector<Type>>>;
inline const Schema& schemas();
inline void need(bool cond){if(!cond)throw std::invalid_argument("ProofGen value/type mismatch");}
inline void guard(Context& b,const Type& t,const Value& v,std::size_t depth=0){
    b.tick();if(depth>256)throw std::runtime_error("ProofGen input depth limit");
    using K=Value::K;
    if(t.kind=="Unit"){need(v.kind==K::Unit);return;}
    if(t.kind=="Bool"){need(v.kind==K::Bool);return;}
    if(t.kind=="Nat"||t.kind=="Int"||t.kind=="BV64"){
        need(v.kind==K::Number);b.check_num(v.num);
        if(t.kind!="Int")need(v.num>=Int(0));
        if(t.kind=="BV64")need(v.num.bit_length()<=64);
        return;
    }
    if(t.kind=="Pair"){need(v.kind==K::Pair&&v.fields&&v.fields->size()==2);
        guard(b,t.args[0],(*v.fields)[0],depth+1);guard(b,t.args[1],(*v.fields)[1],depth+1);return;}
    if(t.kind=="Data"){need(v.kind==K::Data&&v.datatype==t.name&&v.fields);
        auto d=schemas().find(t.name);need(d!=schemas().end());auto c=d->second.find(v.ctor);need(c!=d->second.end()&&c->second.size()==v.fields->size());
        for(std::size_t i=0;i<c->second.size();++i)guard(b,c->second[i],(*v.fields)[i],depth+1);
        return;}
    need(t.kind=="Function"&&v.kind==K::Function&&v.callable&&v.callable->type==t);
}
inline std::uint64_t word(const Int& x){std::uint64_t r=0;for(unsigned i=0;i<64;++i)if(x.test_bit(i))r|=std::uint64_t(1)<<i;return r;}
inline Value result(Context& b,Int x){b.check_num(x);return Value::integer(std::move(x));}
inline Value decimal(Context& b,std::string_view text) {
    const bool negative=text.front()=='-';
    if(negative)text.remove_prefix(1);
    Int value(0);
    while(!text.empty()) {
        b.tick();
        const auto n=text.size()<9?text.size():9;
        std::int64_t factor=1,chunk=0;
        for(char digit:text.substr(0,n)){factor*=10;chunk=chunk*10+(digit-'0');}
        value=value*Int(factor)+Int(chunk);
        b.check_num(value);
        text.remove_prefix(n);
    }
    return Value::integer(negative?-value:std::move(value));
}
inline Value primitive(Context& b,const std::string& op,const std::string& kind,const Vec& v){
    b.tick();
    if(op=="not")return Value::boolean(!v[0].flag);
    if(op=="and")return Value::boolean(v[0].flag&&v[1].flag);
    if(op=="or")return Value::boolean(v[0].flag||v[1].flag);
    if(op=="imp")return Value::boolean(!v[0].flag||v[1].flag);
    if(op=="eq"){if(v[0].kind==Value::K::Unit)return Value::boolean(true);
        if(v[0].kind==Value::K::Bool)return Value::boolean(v[0].flag==v[1].flag);
        return Value::boolean(v[0].num==v[1].num);}
    static const Int zero(0);
    const auto& x=v[0].num;const auto& y=v.size()>1?v[1].num:zero;
    if(op=="lt")return Value::boolean(x<y);
    if(op=="le")return Value::boolean(x<=y);
    if(kind=="BV64"){auto u=word(x),w=word(y);std::uint64_t r=0;
        if(op=="add")r=u+w;else if(op=="sub")r=u-w;else if(op=="mul")r=u*w;
        else if(op=="neg")r=std::uint64_t(0)-u;else if(op=="bitnot")r=~u;
        else if(op=="bitand")r=u&w;else if(op=="bitor")r=u|w;else if(op=="xor")r=u^w;
        else if(op=="shl")r=w>=64?0:u<<w;else if(op=="shr")r=w>=64?0:u>>w;
        else throw std::logic_error("ProofGen unknown word primitive");
        return result(b,Int(std::to_string(r)));}
    if(op=="add")return result(b,x+y);
    if(op=="sub")return result(b,kind=="Nat"&&x<y?Int(0):x-y);
    if(op=="mul"){
        if(!x.is_zero()&&!y.is_zero()&&x.bit_length()+y.bit_length()-1>b.bits)
            throw std::runtime_error("ProofGen integer bit limit");
        return result(b,x*y);
    }
    if(op=="succ")return result(b,x+Int(1));
    if(op=="neg")return result(b,-x);
    throw std::logic_error("ProofGen unknown primitive");
}
inline Value apply(Context& b,const Value& f,const Vec& xs){
    b.tick();need(f.kind==Value::K::Function&&f.callable);auto& ts=f.callable->type.args;
    need(!ts.empty()&&xs.size()+1==ts.size());
    for(std::size_t i=0;i<xs.size();++i)guard(b,ts[i],xs[i]);
    auto r=f.callable->code(b,xs);guard(b,ts.back(),r);return r;
}
inline Value natrec(Context& b,const Value& n,Value base,const Value& step){
    for(Int i(0);i<n.num;i=i+Int(1)){b.tick();base=apply(b,step,Vec{Value::integer(i),base});}return base;
}
using Branches=std::map<std::string,Code>;
using RecFields=std::map<std::string,std::vector<std::size_t>>;
inline Value match(Context& b,const Value& v,const Branches& bs){b.tick();return bs.at(v.ctor)(b,*v.fields);}
inline Value fold(Context& b,const Value& v,const Branches& bs,const RecFields& rf){
    Frame frame(b);
    b.tick();
    auto xs=*v.fields;for(auto i:rf.at(v.ctor))xs.push_back(fold(b,(*v.fields)[i],bs,rf));
    return bs.at(v.ctor)(b,xs);
}
}
)CPP";
inline constexpr const char* cpp_group_runtime=R"CPP(
namespace hp {
struct GroupPath {std::size_t field;Type type;std::vector<unsigned> path;};
struct GroupMethod {Code method;std::vector<GroupPath> paths;};
using Groups=std::map<std::string,std::map<std::string,GroupMethod>>;
inline Value group_fold(Context&,const Value&,std::shared_ptr<const Groups>);
inline Value group_ih(Context& b,const Value& value,const Type& type,const std::vector<unsigned>& path,std::size_t at,std::shared_ptr<const Groups> groups){
    Frame frame(b);b.tick();
    if(at==path.size())return group_fold(b,value,std::move(groups));
    if(path[at]<2)return group_ih(b,value.fields->at(path[at]),type,path,at+1,std::move(groups));
    return Value::function(type,[value,type,path,at,groups=std::move(groups)](Context& context,const Vec& args){
        return group_ih(context,apply(context,value,args),type.args.back(),path,at+1,groups);
    });
}
inline Value group_fold(Context& b,const Value& value,std::shared_ptr<const Groups> groups){
    Frame frame(b);b.tick();const auto& m=groups->at(value.datatype).at(value.ctor);auto args=*value.fields;
    for(const auto& h:m.paths)args.push_back(group_ih(b,value.fields->at(h.field),h.type,h.path,0,groups));
    return m.method(b,args);
}
}
)CPP";
class CppEmitter {
    const Program& p_;Code c_;
    std::string bind(std::string expr){auto v=c_.temp();c_.line("[[maybe_unused]] auto "+v+" = "+expr+";");return v;}
    std::string lambda(const Expr& body,const std::vector<std::string>& names,Env env){
        auto f=c_.temp();auto args=c_.temp();c_.line("hp::Code "+f+" = [=](hp::Context& b, const hp::Vec& "+args+") -> hp::Value {");c_.in();
        c_.line("hp::Frame hp_frame(b);");c_.line("(void)"+args+";");for(std::size_t i=0;i<names.size();++i)env[names[i]]=bind(args+"["+std::to_string(i)+"]");
        auto v=emit(body,env);c_.line("return "+v+";");c_.out();c_.line("};");return f;
    }
    std::string emit(const Expr& e,Env env){
        c_.line("b.tick();");auto kids=[&](){std::vector<std::string> xs;for(auto& x:e.kids)xs.push_back(emit(x,env));return xs;};
        auto vec=[](const std::vector<std::string>& xs){return "hp::Vec{"+join(xs)+"}";};
        switch(e.op){
        case Op::Unit:return bind("hp::Value::unit()");
        case Op::Bool:return bind("hp::Value::boolean("+e.text+")");
        case Op::Number:return bind("hp::decimal(b, "+quote(e.text)+")");
        case Op::Var:return env.at(e.text);
        case Op::Let:{auto x=emit(e.kids[0],env);env[e.text]=x;return emit(e.kids[1],env);}
        case Op::Lambda:{auto f=lambda(e.kids[0],e.names,env);return bind("hp::Value::function("+cpp_type(e.type)+", "+f+")");}
        case Op::Apply:{auto xs=kids();auto f=xs.front();xs.erase(xs.begin());return bind("hp::apply(b, "+f+", "+vec(xs)+")");}
        case Op::Call:return bind(fn(e.text)+"(b, "+vec(kids())+")");
        case Op::Pair:return bind("hp::Value::pair("+join(kids())+")");
        case Op::First:case Op::Second:return bind("(*"+emit(e.kids[0],env)+".fields)["+std::string(e.op==Op::First?"0":"1")+"]");
        case Op::If:{auto cond=emit(e.kids[0],env),r=c_.temp();c_.line("hp::Value "+r+";");c_.line("if ("+cond+".flag) {");c_.in();auto a=emit(e.kids[1],env);c_.line(r+" = "+a+";");c_.out();c_.line("} else {");c_.in();auto d=emit(e.kids[2],env);c_.line(r+" = "+d+";");c_.out();c_.line("}");return r;}
        case Op::Prim:return bind("hp::primitive(b, "+quote(e.text)+", "+quote(type_name(e.type.kind))+", "+vec(kids())+")");
        case Op::NatRec:return bind("hp::natrec(b, "+join(kids())+")");
        case Op::Construct:return bind("hp::Value::data("+quote(e.type.name)+", "+quote(e.text)+", "+vec(kids())+")");
        case Op::Match:case Op::Fold:{auto v=emit(e.kids[0],env);auto& dt=datatype(p_,e.kids[0].type.name);std::vector<std::string> bs,rf;
            for(std::size_t i=0;i<dt.constructors.size();++i){auto& b=e.kids[i+1];auto f=lambda(b.kids[0],b.names,env);bs.push_back("{"+quote(b.text)+", "+f+"}");
                std::vector<std::string> ids;auto& fields=dt.constructors[i].fields;for(std::size_t j=0;j<fields.size();++j)if(fields[j]==e.kids[0].type)ids.push_back(std::to_string(j));rf.push_back("{"+quote(b.text)+", {"+join(ids)+"}}");}
            auto branches="hp::Branches{"+join(bs)+"}";return bind(e.op==Op::Match?"hp::match(b, "+v+", "+branches+")":"hp::fold(b, "+v+", "+branches+", hp::RecFields{"+join(rf)+"})");}
        case Op::GroupFold:{
            auto v=emit(e.kids[0],env);auto results=fold_results(e);Budget budget;std::vector<std::string> groups;
            for(std::size_t i=1;i<e.kids.size();++i){const auto& g=e.kids[i];const auto& d=datatype(p_,g.text);std::vector<std::string> methods;
                for(std::size_t j=0;j<g.kids.size();++j){const auto& m=g.kids[j];auto f=lambda(m.kids[0],m.names,env);std::vector<std::string> hs;
                    for(std::size_t k=0;k<d.constructors[j].fields.size();++k)for(const auto& h:fold_hypotheses(d.constructors[j].fields[k],results,budget)){
                        std::vector<std::string> path;for(auto step:h.path)path.push_back(std::to_string(step));
                        hs.push_back("{"+std::to_string(k)+", "+cpp_type(h.type)+", {"+join(path)+"}}");}
                    methods.push_back("{"+quote(m.text)+", {"+f+", {"+join(hs)+"}}}");}
                groups.push_back("{"+quote(g.text)+", {"+join(methods)+"}}");}
            return bind("hp::group_fold(b, "+v+", std::make_shared<const hp::Groups>(hp::Groups{"+join(groups)+"}))");}
        default:throw Error("unsupported C++ expression");}
    }
public:
    CppEmitter(const Program& p,Limits limits):p_(p),c_(limits,512){}
    std::string run(){
        c_.raw(cpp_runtime);if(has_group_fold(p_))c_.raw(cpp_group_runtime);c_.line("inline const hp::Schema& hp::schemas(){");c_.in();c_.line("static const hp::Schema value = {");c_.in();
        for(auto& d:p_.data){c_.line("{"+quote(d.name)+", {");c_.in();for(auto& k:d.constructors){std::vector<std::string> ts;for(auto& t:k.fields)ts.push_back(cpp_type(t));c_.line("{"+quote(k.name)+", {"+join(ts)+"}},");}c_.out();c_.line("}},");}
        c_.out();c_.line("};");c_.line("return value;");c_.out();c_.line("}");
        for(auto& f:p_.functions)c_.line("[[maybe_unused]] static inline hp::Value "+fn(f.name)+"(hp::Context&, const hp::Vec&);");
        for(auto& f:p_.functions){c_.line("static inline hp::Value "+fn(f.name)+"(hp::Context& b, const hp::Vec& args){");c_.in();c_.line("hp::Frame hp_frame(b);");c_.line("(void)args;");Env env;for(std::size_t i=0;i<f.params.size();++i)env[f.params[i].name]=bind("args["+std::to_string(i)+"]");auto r=emit(f.body,env);c_.line("return "+r+";");c_.out();c_.line("}");}
        auto& f=entry(p_);c_.line("inline hp::Value hp_entry(const hp::Vec& args, std::size_t fuel=2000000, std::size_t bits=4096){");c_.in();c_.line("hp::Context b(fuel,bits);");c_.line("hp::need(args.size()=="+std::to_string(f.params.size())+");");
        for(std::size_t i=0;i<f.params.size();++i)c_.line("hp::guard(b, "+cpp_type(f.params[i].type)+", args["+std::to_string(i)+"]);");
        c_.line("auto out = "+fn(f.name)+"(b,args);");c_.line("hp::guard(b, "+cpp_type(f.result)+", out);");c_.line("return out;");c_.out();c_.line("}");
        c_.line("inline hp::Value hp_apply(const hp::Value& f,const hp::Vec& args,std::size_t fuel=2000000,std::size_t bits=4096){hp::Context b(fuel,bits);return hp::apply(b,f,args);}");
        return c_.take();
    }
};
inline constexpr const char* c_runtime=R"C(/* Henpeck ProofGen - checked bounded C11 computational profile. */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <limits.h>
_Static_assert(CHAR_BIT == 8 && UINT_MAX <= UINT64_MAX && INT_MAX < UINT64_MAX, "ProofGen BV64 ABI");
typedef enum {HP_OK,HP_OVERFLOW,HP_INVALID_ARGUMENT,HP_RESOURCE_LIMIT} hp_status;
static inline bool hp_iadd(int64_t a,int64_t b,int64_t *v){
    if((b>0&&a>INT64_MAX-b)||(b<0&&a<INT64_MIN-b))return false;
    *v=a+b;return true;
}
static inline bool hp_isub(int64_t a,int64_t b,int64_t *v){
    if((b>0&&a<INT64_MIN+b)||(b<0&&a>INT64_MAX+b))return false;
    *v=a-b;return true;
}
static inline bool hp_imul(int64_t a,int64_t b,int64_t *v){
    if(a>0){if((b>0&&a>INT64_MAX/b)||(b<0&&b<INT64_MIN/a))return false;}
    else if(a<0){if((b>0&&a<INT64_MIN/b)||(b<0&&a<INT64_MAX/b))return false;}
    *v=a*b;return true;
}
static inline bool hp_uadd(uint64_t a,uint64_t b,uint64_t *v){
    if(a>UINT64_MAX-b)return false;
    *v=a+b;return true;
}
static inline bool hp_umul(uint64_t a,uint64_t b,uint64_t *v){
    if(b&&a>UINT64_MAX/b)return false;
    *v=a*b;return true;
}
)C";
inline constexpr const char* rust_runtime=R"RS(// Henpeck ProofGen - checked bounded Rust computational profile.
#![allow(dead_code, unused_variables, unused_mut)]
#[derive(Debug,Clone,Copy,PartialEq,Eq)]
pub enum HpError { Overflow, InvalidArgument, ResourceLimit }
fn hp_tick(fuel: &mut u64) -> Result<(),HpError> {
    if *fuel == 0 {return Err(HpError::ResourceLimit);}
    *fuel -= 1;
    Ok(())
}
)RS";
class ScalarEmitter {
    const Program& p_;Code c_;Limits limits_;bool rust_;std::map<std::string,std::string> pairs_;std::vector<std::string> decls_;
    std::string type(const Type& t){
        switch(t.kind){
        case Ty::Unit:return rust_?"()":"uint8_t";
        case Ty::Bool:return "bool";
        case Ty::Int:return rust_?"i64":"int64_t";
        case Ty::Nat:case Ty::BV64:return rust_?"u64":"uint64_t";
        case Ty::Pair:{auto a=type(t.args[0]),b=type(t.args[1]);if(rust_)return "("+a+", "+b+")";auto key=a+"|"+b;
            auto hit=pairs_.find(key);if(hit!=pairs_.end())return hit->second;
            auto name="hp_pair"+std::to_string(pairs_.size());pairs_[key]=name;decls_.push_back("typedef struct { "+a+" first; "+b+" second; } "+name+";");return name;}
        default:throw Error("bounded C/Rust profile rejects residual functions and algebraic datatypes");
        }
    }
    void tick(){c_.line(rust_?"hp_tick(hp_fuel)?;":"if (*hp_fuel == 0) return HP_RESOURCE_LIMIT;");if(!rust_)c_.line("--*hp_fuel;");}
    std::string local(const Type& t,std::string expr){auto v=c_.temp();auto ty=type(t);c_.line(rust_?"let "+v+": "+ty+" = "+expr+";":ty+" "+v+" = "+expr+";");return v;}
    std::string decl(const Type& t,bool mut=false){auto v=c_.temp();auto ty=type(t);c_.line(rust_?"let "+std::string(mut?"mut ":"")+v+": "+ty+";":ty+" "+v+";");return v;}
    std::string constant(const Expr& e){
        auto x=literal(e.text,e.type,limits_);if(e.type.kind==Ty::Int){
            auto lo=Integer(std::string("-9223372036854775808")),hi=Integer(std::string("9223372036854775807"));
            require(x>=lo&&x<=hi,"Int literal out of bounded target i64 range");
            if(x==lo)return rust_?"i64::MIN":"INT64_MIN";
            if(rust_)return e.text+"i64";
            if(x<Integer(0))return "(-INT64_C("+e.text.substr(1)+"))";
            return "INT64_C("+e.text+")";
        }
        require(x.bit_length()<=64,"Nat literal out of bounded target u64 range");return rust_?e.text+"u64":"UINT64_C("+e.text+")";
    }
    std::string checked(const Type& t,std::string_view op,const std::string& a,const std::string& b){
        if(rust_)return local(t,a+".checked_"+std::string(op)+"("+b+").ok_or(HpError::Overflow)?");
        auto r=decl(t);auto prefix=t.kind==Ty::Int?"hp_i":"hp_u";c_.line("if (!"+std::string(prefix)+std::string(op)+"("+a+", "+b+", &"+r+")) return HP_OVERFLOW;");return r;
    }
    std::string primitive(const Expr& e,const std::vector<std::string>& xs){
        auto a=xs[0],b=xs.size()>1?xs[1]:"";auto op=e.text;auto k=e.type.kind;
        if(op=="eq"&&e.kids[0].type.kind==Ty::Unit)return local(e.type,"true");
        if(op=="eq"||op=="lt"||op=="le"||op=="and"||op=="or")
            return local(e.type,a+(op=="eq"?" == ":op=="lt"?" < ":op=="le"?" <= ":op=="and"?" && ":" || ")+b);
        if(op=="imp")return local(e.type,"!"+a+" || "+b);
        if(op=="not")return local(e.type,"!"+a);
        if(op=="neg"){
            if(k==Ty::BV64)return local(e.type,rust_?a+".wrapping_neg()":"UINT64_C(0) - "+a);
            if(rust_)return local(e.type,a+".checked_neg().ok_or(HpError::Overflow)?");
            c_.line("if ("+a+" == INT64_MIN) return HP_OVERFLOW;");return local(e.type,"-"+a);
        }
        if(op=="bitnot")return local(e.type,(rust_?"!":"~")+a);
        if(op=="bitand"||op=="bitor"||op=="xor")return local(e.type,a+(op=="bitand"?" & ":op=="bitor"?" | ":" ^ ")+b);
        if(op=="shl"||op=="shr"){
            auto s=op=="shl"?" << ":" >> ";
            return local(e.type,rust_?"if "+b+" >= 64 {0} else {"+a+s+b+"}":"("+b+" >= UINT64_C(64) ? UINT64_C(0) : "+a+s+b+")");
        }
        if(op=="succ")return checked(e.type,"add",a,rust_?"1u64":"UINT64_C(1)");
        if(op=="sub"&&k==Ty::Nat)return local(e.type,rust_?a+".saturating_sub("+b+")":"("+a+" < "+b+" ? UINT64_C(0) : "+a+" - "+b+")");
        if(op=="add"||op=="sub"||op=="mul"){
            if(k==Ty::BV64)return local(e.type,rust_?a+".wrapping_"+op+"("+b+")":a+(op=="add"?" + ":op=="sub"?" - ":" * ")+b);
            return checked(e.type,op,a,b);
        }
        throw Error("bounded target unknown primitive");
    }
    std::string emit(const Expr& e,Env env){
        auto value=expression(e,std::move(env));
        if(!rust_)c_.line("(void)"+value+";");
        return value;
    }
    std::string expression(const Expr& e,Env env){
        tick();auto kids=[&](){std::vector<std::string> xs;for(auto& x:e.kids)xs.push_back(emit(x,env));return xs;};
        switch(e.op){
        case Op::Unit:return local(e.type,rust_?"()":"0");
        case Op::Bool:return local(e.type,e.text);
        case Op::Number:return local(e.type,constant(e));
        case Op::Var:return env.at(e.text);
        case Op::Let:{auto x=emit(e.kids[0],env);env[e.text]=x;return emit(e.kids[1],env);}
        case Op::Pair:{auto xs=kids();return local(e.type,rust_?"("+join(xs)+")":"("+type(e.type)+"){"+join(xs)+"}");}
        case Op::First:case Op::Second:return local(e.type,emit(e.kids[0],env)+(rust_?(e.op==Op::First?".0":".1"):(e.op==Op::First?".first":".second")));
        case Op::If:{auto cond=emit(e.kids[0],env),r=decl(e.type);c_.line(rust_?"if "+cond+" {":"if ("+cond+") {");c_.in();auto a=emit(e.kids[1],env);c_.line(r+" = "+a+";");c_.out();c_.line("} else {");c_.in();auto d=emit(e.kids[2],env);c_.line(r+" = "+d+";");c_.out();c_.line("}");return r;}
        case Op::Prim:return primitive(e,kids());
        case Op::Call:{auto xs=kids();
            if(rust_){xs.push_back("hp_fuel");xs.push_back("hp_depth + 1");return local(e.type,fn(e.text)+"("+join(xs)+")?");}
            auto r=decl(e.type);xs.push_back("&"+r);xs.push_back("hp_fuel");xs.push_back("hp_depth + 1");
            auto st=c_.temp();c_.line("hp_status "+st+" = "+fn(e.text)+"("+join(xs)+");");
            c_.line("if ("+st+" != HP_OK) return "+st+";");return r;}
        case Op::Apply:{auto& f=e.kids[0];require(f.op==Op::Lambda,"bounded target requires direct lambda application");tick();
            std::vector<std::string> xs;for(std::size_t i=1;i<e.kids.size();++i)xs.push_back(emit(e.kids[i],env));
            for(std::size_t i=0;i<f.names.size();++i)env[f.names[i]]=xs[i];
            return emit(f.kids[0],env);}
        case Op::NatRec:{auto n=emit(e.kids[0],env),base=emit(e.kids[1],env);auto& step=e.kids[2];require(step.op==Op::Lambda,"bounded target NatRec requires direct lambda step");tick();
            auto acc=decl(e.type,true);c_.line(acc+" = "+base+";");auto i=c_.temp();c_.line(rust_?"let mut "+i+" = 0u64;":"uint64_t "+i+" = 0;");c_.line(rust_?"while "+i+" < "+n+" {":"while ("+i+" < "+n+") {");c_.in();tick();env[step.names[0]]=i;env[step.names[1]]=acc;auto r=emit(step.kids[0],env);c_.line(acc+" = "+r+";");c_.line(rust_?i+" += 1;":"++"+i+";");c_.out();c_.line("}");return acc;}
        default:throw Error("bounded C/Rust profile rejects residual functions and algebraic datatypes");
        }
    }
    std::string sig(const Function& f,const std::vector<std::string>& names,std::string name,bool exported=false,bool fuel_arg=true){
        std::vector<std::string> args;for(std::size_t i=0;i<names.size();++i)args.push_back(rust_?names[i]+": "+type(f.params[i].type):type(f.params[i].type)+" "+names[i]);
        if(rust_){
            if(fuel_arg)args.push_back(exported?"fuel: u64":"hp_fuel: &mut u64");
            if(!exported)args.push_back("hp_depth: u8");
            return std::string(exported?"pub fn ":"fn ")+name+"("+join(args)+") -> Result<"+type(f.result)+",HpError>";
        }
        args.push_back(type(f.result)+"* hp_out");
        if(fuel_arg)args.push_back(exported?"uint64_t fuel":"uint64_t* hp_fuel");
        if(!exported)args.push_back("unsigned hp_depth");
        return std::string(exported?"":"static inline ")+"hp_status "+name+"("+join(args)+")";
    }
    void guard(const Type& t,const std::string& x){
        if(rust_)return;
        if(t.kind==Ty::Unit)c_.line("if ("+x+" != 0) return HP_INVALID_ARGUMENT;");
        if(t.kind==Ty::Pair){guard(t.args[0],x+".first");guard(t.args[1],x+".second");}
    }
public:
    ScalarEmitter(const Program& p,bool rust,Limits limits):p_(p),c_(limits,512),limits_(limits),rust_(rust){}
    std::string run(){
        if(!rust_){for(auto& f:p_.functions){std::vector<std::string> names;for(std::size_t i=0;i<f.params.size();++i)names.push_back("a"+std::to_string(i));c_.line(sig(f,names,fn(f.name))+";");}}
        for(auto& f:p_.functions){Env env;std::vector<std::string> names;for(auto& a:f.params){auto v=c_.temp();env[a.name]=v;names.push_back(v);}
            c_.line(sig(f,names,fn(f.name))+" {");c_.in();
            c_.line(rust_?"if hp_depth == 128 {return Err(HpError::ResourceLimit);}":"if (hp_depth == 128) return HP_RESOURCE_LIMIT;");
            if(!rust_)for(auto& n:names)c_.line("(void)"+n+";");
            auto r=emit(f.body,env);
            c_.line(rust_?"Ok("+r+")":"*hp_out = "+r+";");if(!rust_)c_.line("return HP_OK;");c_.out();c_.line("}");}
        auto& f=entry(p_);std::vector<std::string> names;for(std::size_t i=0;i<f.params.size();++i)names.push_back("a"+std::to_string(i));
        c_.line(sig(f,names,"hp_entry_with_fuel",true)+" {");c_.in();auto args=names;
        if(rust_){c_.line("let mut fuel = fuel;");args.push_back("&mut fuel");args.push_back("0");c_.line(fn(f.name)+"("+join(args)+")");}
        else {c_.line("if (hp_out == NULL) return HP_INVALID_ARGUMENT;");
            for(auto helper:{"hp_iadd","hp_isub","hp_imul","hp_uadd","hp_umul"})c_.line("(void)"+std::string(helper)+";");
            for(const auto& function:p_.functions)c_.line("(void)"+fn(function.name)+";");
            for(std::size_t i=0;i<names.size();++i)guard(f.params[i].type,names[i]);
            auto r=decl(f.result);args.push_back("&"+r);args.push_back("&fuel");args.push_back("0");
            c_.line("hp_status st = "+fn(f.name)+"("+join(args)+");");c_.line("if (st == HP_OK) *hp_out = "+r+";");c_.line("return st;");}
        c_.out();c_.line("}");c_.line(sig(f,names,"hp_entry",true,false)+" {");c_.in();args=names;if(!rust_)args.push_back("hp_out");args.push_back(rust_?"2000000u64":"UINT64_C(2000000)");c_.line(std::string(rust_?"":"return ")+"hp_entry_with_fuel("+join(args)+")"+(rust_?"":";"));c_.out();c_.line("}");
        Code result(limits_,0);
        result.raw(rust_?rust_runtime:c_runtime);
        for(const auto& d:decls_)result.line(d);
        result.raw(c_.take());
        return result.take();
    }
};
}
inline std::string imperative_contract(std::string_view target){
    if(target=="python"||target=="python3"||target=="cpp"||target=="c++")return "exact integer and modular BV64 semantics on successful execution, with explicit fuel, integer-bit and depth bounds; trusted typed callbacks";
    if(target=="c"||target=="rust")return "checked bounded scalar/pair profile: i64 Int, u64 Nat, modular BV64; overflow and fuel exhaustion are non-success; first-order plus direct lambda application/NatRec";
    throw Error("unknown imperative target");
}
inline std::string emit_imperative(const Program& p,std::string_view target,Limits limits={}){
    verify(p,limits);std::string r;
    if(target=="python"||target=="python3")r=imperative_detail::PythonEmitter(p,limits).run();
    else if(target=="cpp"||target=="c++")r=imperative_detail::CppEmitter(p,limits).run();
    else if(target=="c"||target=="rust")r=imperative_detail::ScalarEmitter(p,target=="rust",limits).run();
    else throw Error("unknown imperative target");
    bounded(r.size()<=limits.bytes,"generated source byte limit");return r;
}
}
