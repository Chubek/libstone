#include <capsule/reference.hpp>
#include <libir/Typed3AC.hpp>
#include <algorithm>
#include <charconv>
#include <sstream>
#include <array>
#include <limits>

namespace capsule::reference {
namespace {
constexpr std::string_view target_description="capsule.portable-rpn/u8-u32/v1";
constexpr std::string_view semantic_description="pure total unsigned modular add sub mul; observable result only; arity and width invariant; no effects/v1";
constexpr std::size_t max_ops=2048;
enum class Op { Constant, Input, Add, Sub, Mul };
struct Ins {Op op;std::uint32_t value=0;};
struct Program {unsigned width=0, arity=0;std::vector<Ins> code;};
void check(bool b,std::string_view reason){if(!b)throw Error(std::string(reason));}
std::uint32_t number(std::string_view s){std::uint32_t n=0;auto p=std::from_chars(s.data(),s.data()+s.size(),n);check(!s.empty()&&p.ec==std::errc{}&&p.ptr==s.data()+s.size(),"invalid unsigned integer");return n;}
std::uint32_t mask(unsigned width){return width==32?UINT32_MAX:255u;}
std::uint32_t arithmetic(Op op,std::uint32_t a,std::uint32_t b,unsigned width){switch(op){case Op::Add:return (a+b)&mask(width);case Op::Sub:return (a-b)&mask(width);case Op::Mul:return std::uint32_t(std::uint64_t(a)*b)&mask(width);default:throw Error("not an arithmetic operation");}}
// Explicit ASCII tokenizer, independent of host locale.
std::vector<std::string_view> tokens(std::string_view source){check(source.size()<=65536,"reference input too large");std::vector<std::string_view> t;auto ws=[](char c){return c==' '||c=='\t'||c=='\r'||c=='\n';};for(std::size_t i=0;i<source.size();){if(ws(source[i])){++i;continue;}if(source[i]=='#'){while(i<source.size()&&source[i]!='\n')++i;continue;}auto a=i;while(i<source.size()&&!ws(source[i])&&source[i]!='#')++i;t.push_back(source.substr(a,i-a));check(t.size()<=max_ops+3,"too many instructions");}return t;}
Program parse(std::string_view source){auto ts=tokens(source);check(ts.size()>=4&&ts[0]=="rpn1","expected rpn1 width arity instructions");Program p;p.width=number(ts[1]);p.arity=number(ts[2]);check((p.width==8||p.width==32)&&p.arity<=8,"unsupported type or arity");unsigned depth=0;for(std::size_t at=3;at<ts.size();++at){auto t=ts[at];Ins ins{};if(t=="add"||t=="sub"||t=="mul"){check(depth>=2,"stack underflow");--depth;ins.op=t=="add"?Op::Add:t=="sub"?Op::Sub:Op::Mul;}else if(t.starts_with('x')){ins={Op::Input,number(t.substr(1))};check(ins.value<p.arity,"input out of scope");++depth;}else{ins={Op::Constant,number(t)};check(ins.value<=mask(p.width),"constant outside width");++depth;}p.code.push_back(ins);}check(depth==1,"expression must have exactly one result");return p;}
Bytes serialize(const Program& p){Bytes b="rpn1 "+std::to_string(p.width)+" "+std::to_string(p.arity)+"\n";for(auto& i:p.code){switch(i.op){case Op::Constant:b+=std::to_string(i.value);break;case Op::Input:b+='x';b+=std::to_string(i.value);break;case Op::Add:b+="add";break;case Op::Sub:b+="sub";break;case Op::Mul:b+="mul";break;}b+='\n';}return b;}
// Adapt to actual Firestone typed 3AC. It checks type and defined-before-use
// independently of the frontend stack shape; it does not prove equivalence.
void verify_3ac(const Program& p){using namespace firestone::ir;Typed3AC ir;auto ty=Type::integer(p.width);std::vector<ValueId> args;for(unsigned i=0;i<p.arity;++i)args.push_back(ir.create_register(ty,true));std::vector<Operand> stack;
    for(auto& x:p.code){if(x.op==Op::Input)stack.push_back(Operand::ref(args[x.value]));else if(x.op==Op::Constant)stack.push_back(Operand::constant(x.value,ty));else{auto b=stack.back();stack.pop_back();auto a=stack.back();stack.pop_back();auto op=x.op==Op::Add?Opcode::Add:x.op==Op::Sub?Opcode::Sub:Opcode::Mul;stack.push_back(Operand::ref(ir.compute(op,ty,{a,b})));}}
    ir.emit({Opcode::Return,std::nullopt,Type::void_type(),{stack.back()},{},{},{}});auto d=ir.verify();check(d.empty(),d.empty()?"":d.front().message);
}
Program parse_ir(std::string_view s){auto p=parse(s);check(serialize(p)==s,"noncanonical reference IR");verify_3ac(p);return p;}
std::uint32_t eval(const Program& p,const std::vector<std::uint32_t>& args){check(args.size()==p.arity,"arity mismatch");for(auto a:args)check(a<=mask(p.width),"argument out of width");std::vector<std::uint32_t> s;for(auto& i:p.code){if(i.op==Op::Constant)s.push_back(i.value);else if(i.op==Op::Input)s.push_back(args[i.value]);else{auto rhs=s.back();s.pop_back();auto lhs=s.back();s.back()=arithmetic(i.op,lhs,rhs,p.width);}}return s.back();}
struct Affine {std::array<std::uint32_t,9> a{};bool known=true;};
bool constant(const Affine& a){return a.known&&std::all_of(a.a.begin()+1,a.a.end(),[](auto n){return n==0;});}
Affine normal(Context& c,const Program& p){std::vector<Affine> s;for(auto& i:p.code){c.tick();if(i.op==Op::Constant||i.op==Op::Input){Affine a;if(i.op==Op::Constant)a.a[0]=i.value;else a.a[i.value+1]=1;s.push_back(a);continue;}
    auto b=s.back();s.pop_back();auto a=s.back();s.pop_back();Affine x;if(!a.known||!b.known)x.known=false;else if(i.op==Op::Mul){if(constant(a)||constant(b)){if(!constant(a))std::swap(a,b);for(std::size_t k=0;k<x.a.size();++k)x.a[k]=arithmetic(Op::Mul,a.a[0],b.a[k],p.width);}else x.known=false;}else for(std::size_t k=0;k<x.a.size();++k)x.a[k]=arithmetic(i.op,a.a[k],b.a[k],p.width);s.push_back(x);}return s.back();}
std::string form(const Affine& a){std::string x;for(auto n:a.a)x+=std::to_string(n)+" ";return x;}
std::string vector_text(const std::vector<std::uint32_t>& a){std::string s;for(auto n:a)s+=std::to_string(n)+" ";return s;}
void model(Context& c){check(c.target()==target_description&&c.semantics()==semantic_description,"reference target/semantics mismatch");}
Component identity(Store& s,std::string name){auto implementation=s.put("capsule builtin "+name+"/v1 (native identity additionally bound to executable hash)");return {std::move(name),"1",std::move(implementation)};}

bool combine_offset(std::vector<Ins>& code,Op op,std::uint32_t offset,unsigned width){
    if(code.size()<3||(op!=Op::Add&&op!=Op::Sub))return false;
    const auto inner=code.back().op;
    auto& literal=code[code.size()-2];
    if((inner!=Op::Add&&inner!=Op::Sub)||literal.op!=Op::Constant)return false;

    // Keep the inner operator: (x - a) + b is x - (a - b), modulo 2^width.
    const auto combined=arithmetic(inner==op?Op::Add:Op::Sub,literal.value,offset,width);
    if(combined==0){
        code.pop_back();
        code.pop_back();
    }else{
        literal.value=combined;
    }
    return true;
}
}
Bytes canonicalize(std::string_view source){auto p=parse(source);verify_3ac(p);return serialize(p);}
std::uint32_t evaluate(std::string_view ir,const std::vector<std::uint32_t>& args){return eval(parse_ir(ir),args);}
Bytes fold(Context& c,std::string_view ir){
    model(c);
    auto profile=c.input("profile");
    check(c.environment("locale")=="C"&&c.environment("schedule")=="serial","unsupported pinned environment");
    auto p=parse_ir(ir);
    if(profile=="retain")return Bytes(ir);
    check(profile=="fold","unknown profile observation");

    struct Expr {std::vector<Ins> code;std::optional<std::uint32_t> value;};
    std::vector<Expr> stack;
    for(const auto& i:p.code){
        c.tick();
        if(i.op==Op::Constant||i.op==Op::Input){
            stack.push_back({{i},i.op==Op::Constant?std::optional(i.value):std::nullopt});
            continue;
        }
        auto b=std::move(stack.back());
        stack.pop_back();
        auto a=std::move(stack.back());
        stack.pop_back();
        if(a.value&&b.value){
            auto n=arithmetic(i.op,*a.value,*b.value,p.width);
            stack.push_back({{{Op::Constant,n}},n});
        }else if(((i.op==Op::Add||i.op==Op::Sub)&&b.value==0)||(i.op==Op::Mul&&b.value==1)){
            stack.push_back(std::move(a));
        }else if((i.op==Op::Add&&a.value==0)||(i.op==Op::Mul&&a.value==1)){
            stack.push_back(std::move(b));
        }else if(i.op==Op::Mul&&(a.value==0||b.value==0)){
            stack.push_back({{{Op::Constant,0}},0});
        }else if(b.value&&combine_offset(a.code,i.op,*b.value,p.width)){
            stack.push_back(std::move(a));
        }else if(i.op==Op::Add&&a.value&&combine_offset(b.code,i.op,*a.value,p.width)){
            stack.push_back(std::move(b));
        }else{
            c.tick(b.code.size());
            a.code.insert(a.code.end(),b.code.begin(),b.code.end());
            a.code.push_back(i);
            a.value.reset();
            stack.push_back(std::move(a));
        }
    }
    p.code=std::move(stack.back().code);
    verify_3ac(p);
    return serialize(p);
}
Validation validate(Context& c,std::string_view reference,std::string_view candidate){model(c);Program a,b;try{a=parse_ir(reference);b=parse_ir(candidate);}catch(const Error&){return {Verdict::Refuted,"structural/type/definition verification",0,"invalid typed IR"};}if(a.arity!=b.arity||a.width!=b.width)return {Verdict::Refuted,"observable signature",0,"signature changed"};
    if(reference==candidate)return {Verdict::Proven,"identical canonical typed IR under pure total modular model",0,"identity certificate"};
    auto left=normal(c,a),right=normal(c,b);if(left.known&&right.known&&left.a==right.a)return {Verdict::Proven,"universal affine equality modulo 2^"+std::to_string(a.width),0,"affine coefficients lhs "+form(left)+"\nrhs "+form(right)};
    // Independent evaluator: exhaustive for <= 2 byte-valued inputs,
    // otherwise deterministic adversarial/random differential samples.
    bool exhaustive=a.width==8&&a.arity<=2;std::uint64_t count=exhaustive?(1ULL<<(8*a.arity)):256;std::vector<std::uint32_t> args(a.arity);
    for(std::uint64_t i=0;i<count;++i){c.tick(a.code.size()+b.code.size()+1);for(unsigned j=0;j<a.arity;++j){if(exhaustive)args[j]=std::uint32_t((i>>(j*8))&255);else if(i<4)args[j]=std::array<std::uint32_t,4>{0,1,mask(a.width),mask(a.width)/2}[i];else args[j]=std::uint32_t(c.random())&mask(a.width);}auto x=eval(a,args),y=eval(b,args);if(x!=y)return {Verdict::Refuted,"differential execution under recorded modular model",i+1,"inputs "+vector_text(args)+"reference "+std::to_string(x)+" candidate "+std::to_string(y)};}
    if(exhaustive)return {Verdict::Bounded,"all inputs of recorded u8 signature only",count,"exhaustive domain checked: "+std::to_string(count)};
    return {Verdict::Tested,"256 deterministic samples; not universal equivalence",count,"sampled equality only"};
}
Registry registry(Store& s,const Digest& exe){(void)s.get(exe);Registry r(exe);r.set_recipe_checker([](const Store& store,const Recipe& recipe){check(store.get(recipe.target)==target_description&&store.get(recipe.semantics)==semantic_description,"reference target/semantics mismatch");check(canonicalize(store.get(recipe.source))==store.get(recipe.ir),"source and initial IR do not correspond");});r.add_pass(identity(s,"rpn-fold"),fold);r.add_validator(identity(s,"rpn-validate"),validate);r.add_guard(identity(s,"modular-guard"),[](Context& c,std::string_view v){model(c);return v=="unsigned-modular";});return r;}
Recipe recipe(Store& s,std::string_view source,const Digest& exe,Options o){(void)s.get(exe);Recipe r;r.source=s.put(source);r.ir=s.put(canonicalize(source));r.target=s.put(target_description);r.toolchain=exe;r.semantics=s.put(semantic_description);r.revision=o.revision;r.seed=o.seed;r.reproducibility=o.reproducibility;r.allow_bounded=o.allow_bounded;
    r.inputs["profile"]={Category::Observation,s.put(o.profile),o.profile_epoch,r.target};r.inputs["wrap-model"]={Category::Assumption,s.put("unsigned-modular"),0,{}};r.environment["locale"]={true,"C"};r.environment["schedule"]={true,"serial"};r.environment["wall-clock"]={false,{}};r.environment["machine-id"]={false,{}};
    Stage st;st.pass=identity(s,"rpn-fold");st.validator=identity(s,"rpn-validate");st.guard="wrap-model";st.guard_checker=identity(s,"modular-guard");st.reads={"profile","wrap-model"};st.environment={"locale","schedule"};st.budget={20000000,max_blob};r.stages={std::move(st)};(void)encode(r);return r;}
}
