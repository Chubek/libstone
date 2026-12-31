#ifndef LAZULI_NATIVE_HPP
#define LAZULI_NATIVE_HPP
#include "ast.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef LAZULI_WITH_MLVM
#if __has_include(<MLVM/ir/compiler.h>)
#include <MLVM/backend/native.h>
#include <MLVM/ir/compiler.h>
#else
#include <MLVM/bekern/bekern.h>
#include <MLVM/ilkern/ilkern.h>
#endif
#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#endif
#endif

namespace lazuli::native {
// This intentionally separate AOT profile accepts only a closed scalar program.
// Every admitted intermediate has a checked exact signed 64-bit value. In Ruby,
// arbitrary precision integer promotion is observable; we reject rather than wrap.
enum class ValueKind { Integer, Boolean, Nil };
enum class Op { Constant, Add, Sub, Mul, Div, Mod, Neg, BitNot, BitAnd, BitOr, BitXor,
                Eq, Ne, Lt, Le, Gt, Ge, Cmp, Not };
using Id = std::uint32_t;
inline constexpr Id no_id = std::numeric_limits<Id>::max();
struct Scalar { ValueKind kind{ValueKind::Nil}; std::int64_t value{}; };
struct Instruction { Op op{Op::Constant}; ValueKind type{ValueKind::Nil}; Id left{no_id}, right{no_id}; std::int64_t literal{}; Span span{}; };
struct IR { std::vector<Instruction> instructions; Id result{no_id}; ValueKind result_kind{ValueKind::Nil}; };
struct Limits { std::size_t instructions{16384}; std::size_t depth{128}; std::size_t loop_iterations{1024}; std::size_t machine_instructions{131072}; };
class CompileError : public std::runtime_error {
public:
    Span span;
    CompileError(Span s, std::string message): std::runtime_error("Lazuli native at byte " + std::to_string(s.begin) + ": " + message), span(s) {}
};
inline const char* type_name(ValueKind kind) {
    switch(kind){case ValueKind::Integer:return "i64";case ValueKind::Boolean:return "i1";case ValueKind::Nil:return "ruby.nil";}
    throw std::invalid_argument("invalid scalar type");
}
inline const char* op_name(Op op) {
    switch(op){case Op::Constant:return "const";case Op::Add:return "add";case Op::Sub:return "sub";case Op::Mul:return "mul";
    case Op::Div:return "ruby.div_floor";case Op::Mod:return "ruby.mod_floor";case Op::Neg:return "neg";case Op::BitNot:return "bitnot";
    case Op::BitAnd:return "and";case Op::BitOr:return "or";case Op::BitXor:return "xor";case Op::Eq:return "eq";case Op::Ne:return "ne";
    case Op::Lt:return "lt";case Op::Le:return "le";case Op::Gt:return "gt";case Op::Ge:return "ge";case Op::Cmp:return "ruby.cmp";case Op::Not:return "ruby.not";}
    throw std::invalid_argument("invalid scalar opcode");
}
namespace detail {
inline constexpr auto imin = std::numeric_limits<std::int64_t>::min();
inline constexpr auto imax = std::numeric_limits<std::int64_t>::max();
[[noreturn]] inline void fail(Span s, const std::string& msg) {throw CompileError(s,msg);}
inline std::int64_t add(std::int64_t a,std::int64_t b, Span s) {
    if ((b>0 && a>imax-b)||(b<0 && a<imin-b)) fail(s,"integer overflow requires Ruby bignum promotion");
    return a+b;
}
inline std::int64_t sub(std::int64_t a,std::int64_t b, Span s) {
    if ((b>0 && a<imin+b)||(b<0 && a>imax+b)) fail(s,"integer overflow requires Ruby bignum promotion");
    return a-b;
}
inline std::int64_t mul(std::int64_t a,std::int64_t b, Span s) {
    if ((a>0 && ((b>0 && a>imax/b)||(b<0 && b<imin/a))) ||
        (a<0 && ((b>0 && a<imin/b)||(b<0 && a<imax/b)))) fail(s,"integer overflow requires Ruby bignum promotion");
    return a*b;
}
inline std::int64_t div_floor(std::int64_t a,std::int64_t b,Span s) {
    if(!b) fail(s,"divided by 0 (ZeroDivisionError)");
    if(a==imin&&b==-1) fail(s,"integer overflow requires Ruby bignum promotion");
    auto q=a/b,r=a%b;
    return q-((r!=0)&&((r<0)!=(b<0)));
}
inline std::int64_t mod_floor(std::int64_t a,std::int64_t b,Span s) {
    if(!b) fail(s,"divided by 0 (ZeroDivisionError)");
    if(a==imin&&b==-1)return 0;
    auto r=a%b;
    return r+(((r!=0)&&((r<0)!=(b<0)))?b:0);
}
inline bool truthy(Scalar a) noexcept {return a.kind==ValueKind::Integer||(a.kind==ValueKind::Boolean&&a.value!=0);}
inline bool same(Scalar a,Scalar b) noexcept {return a.kind==b.kind&&a.value==b.value;}
inline unsigned arity(Op op) {
    switch(op){case Op::Constant:return 0;case Op::Neg:case Op::BitNot:case Op::Not:return 1;
    case Op::Add:case Op::Sub:case Op::Mul:case Op::Div:case Op::Mod:case Op::BitAnd:case Op::BitOr:case Op::BitXor:
    case Op::Eq:case Op::Ne:case Op::Lt:case Op::Le:case Op::Gt:case Op::Ge:case Op::Cmp:return 2;}
    throw std::invalid_argument("invalid scalar opcode");
}
inline Scalar calculate(const Instruction& ins,Scalar a={},Scalar b={}) {
    auto integer=[](std::int64_t n){return Scalar{ValueKind::Integer,n};};
    auto boolean=[](bool n){return Scalar{ValueKind::Boolean,n?1:0};};
    if(ins.op==Op::Constant) {
        switch(ins.type){case ValueKind::Integer:break;case ValueKind::Boolean:if(ins.literal!=0&&ins.literal!=1) fail(ins.span,"invalid Boolean constant");break;
        case ValueKind::Nil:if(ins.literal!=0)fail(ins.span,"invalid nil constant");break;default:fail(ins.span,"invalid scalar type");}
        return {ins.type,ins.literal};
    }
    if(ins.op==Op::Not)return boolean(!truthy(a));
    if(ins.op==Op::Eq)return boolean(same(a,b));
    if(ins.op==Op::Ne)return boolean(!same(a,b));
    if(a.kind!=ValueKind::Integer||(arity(ins.op)==2&&b.kind!=ValueKind::Integer)) fail(ins.span,"scalar operator requires Integer operands");
    switch(ins.op){case Op::Add:return integer(add(a.value,b.value,ins.span));case Op::Sub:return integer(sub(a.value,b.value,ins.span));
    case Op::Mul:return integer(mul(a.value,b.value,ins.span));case Op::Div:return integer(div_floor(a.value,b.value,ins.span));
    case Op::Mod:return integer(mod_floor(a.value,b.value,ins.span));case Op::Neg:return integer(sub(0,a.value,ins.span));
    case Op::BitNot:return integer(~a.value);case Op::BitAnd:return integer(a.value&b.value);case Op::BitOr:return integer(a.value|b.value);
    case Op::BitXor:return integer(a.value^b.value);case Op::Lt:return boolean(a.value<b.value);case Op::Le:return boolean(a.value<=b.value);
    case Op::Gt:return boolean(a.value>b.value);case Op::Ge:return boolean(a.value>=b.value);case Op::Cmp:return integer(a.value>b.value?1:a.value<b.value?-1:0);
    default:fail(ins.span,"unsupported scalar operation");}
}
inline std::int64_t parse_integer(std::string_view text,Span span,bool negate=false) {
    if(text.empty())fail(span,"empty Integer literal");
    if(text.front()=='-'||text.front()=='+') {if(text.front()=='-')negate=!negate;text.remove_prefix(1);}
    unsigned base=10;
    if(text.size()>1&&text.front()=='0') {
        switch(text[1]){case 'x':case 'X':base=16;text.remove_prefix(2);break;case 'b':case 'B':base=2;text.remove_prefix(2);break;
        case 'o':case 'O':base=8;text.remove_prefix(2);break;case 'd':case 'D':base=10;text.remove_prefix(2);break;
        default:base=8;break;}
    }
    std::uint64_t value=0,limit=static_cast<std::uint64_t>(imax)+(negate?1u:0u);
    bool digit=false;
    for(char c:text) {
        if(c=='_'&&digit){digit=false;continue;}
        unsigned n=c>='0'&&c<='9'?static_cast<unsigned>(c-'0'):c>='a'&&c<='f'?static_cast<unsigned>(c-'a'+10):c>='A'&&c<='F'?static_cast<unsigned>(c-'A'+10):99u;
        if(n>=base)fail(span,"unsupported Integer literal");
        if(value>(limit-n)/base)fail(span,"Integer literal requires Ruby bignum promotion");
        value=value*base+n;digit=true;
    }
    if(!digit)fail(span,"invalid Integer literal");
    if(negate&&value==static_cast<std::uint64_t>(imax)+1)return imin;
    return negate?-static_cast<std::int64_t>(value):static_cast<std::int64_t>(value);
}
inline bool scalar_type(ValueKind t) noexcept {return t==ValueKind::Integer||t==ValueKind::Boolean||t==ValueKind::Nil;}
inline ValueKind result_type(Op op,ValueKind constant=ValueKind::Integer) {
    switch(op){case Op::Constant:return constant;case Op::Eq:case Op::Ne:case Op::Lt:case Op::Le:case Op::Gt:case Op::Ge:case Op::Not:return ValueKind::Boolean;default:return ValueKind::Integer;}
}
struct ReturnSignal {Id result;};struct BreakSignal {Id result;}; struct NextSignal {};
class Lowerer {
    Limits limits_;
    IR ir_;
    std::vector<Scalar> known_;
    std::map<std::string,Id> locals_;
    std::map<std::string,const Node*> methods_;
    std::size_t visits_{},iterations_{},loop_depth_{};
    Id append(Instruction ins) {
        if(ir_.instructions.size()>=limits_.instructions||ir_.instructions.size()>=no_id)fail(ins.span,"native IR instruction budget exceeded");
        auto value=calculate(ins,ins.left==no_id?Scalar{}:known_.at(ins.left),ins.right==no_id?Scalar{}:known_.at(ins.right));
        if(ins.type!=value.kind)fail(ins.span,"native IR result type mismatch");
        const auto id=static_cast<Id>(known_.size());ir_.instructions.push_back(ins);known_.push_back(value);return id;
    }
    Id literal(Span s,ValueKind k,std::int64_t value=0){return append({Op::Constant,k,no_id,no_id,value,s});}
    Id unary(Span s,Op op,Id a){return append({op,result_type(op),a,no_id,0,s});}
    Id binary(Span s,Op op,Id a,Id b){return append({op,result_type(op),a,b,0,s});}
    Id power(Span s,Id lhs,Id rhs){
        auto exponent=known_[rhs];if(exponent.kind!=ValueKind::Integer||exponent.value<0||known_[lhs].kind!=ValueKind::Integer)fail(s,"native exponentiation requires a nonnegative Integer exponent");
        auto n=static_cast<std::uint64_t>(exponent.value);Id result=literal(s,ValueKind::Integer,1),base=lhs;
        while(n){if(n&1)result=binary(s,Op::Mul,result,base);n>>=1;if(n)base=binary(s,Op::Mul,base,base);}return result;
    }
    Id shift(Span s,Id lhs,Id rhs,bool left){
        if(known_[lhs].kind!=ValueKind::Integer||known_[rhs].kind!=ValueKind::Integer)fail(s,"native shifts require Integer operands");
        auto count=known_[rhs].value;std::uint64_t n=count<0?std::uint64_t(0)-static_cast<std::uint64_t>(count):static_cast<std::uint64_t>(count);
        if(count<0)left=!left;
        if(n>63){if(left&&known_[lhs].value!=0)fail(s,"left shift requires Ruby bignum promotion");n=63;}
        auto two=literal(s,ValueKind::Integer,2);while(n--)lhs=binary(s,left?Op::Mul:Op::Div,lhs,two);return lhs;
    }
    Id operation(Span s,std::string_view op,Id a,Id b){
        if(op=="**")return power(s,a,b);
        if(op=="<<"||op==">>")return shift(s,a,b,op=="<<");
        constexpr std::pair<std::string_view,Op> names[]={{"+",Op::Add},{"-",Op::Sub},{"*",Op::Mul},{"/",Op::Div},{"%",Op::Mod},
           {"&",Op::BitAnd},{"|",Op::BitOr},{"^",Op::BitXor},{"==",Op::Eq},{"===",Op::Eq},{"!=",Op::Ne},{"<",Op::Lt},{"<=",Op::Le},{">",Op::Gt},{">=",Op::Ge},{"<=>",Op::Cmp}};
        for(auto item:names)if(op==item.first)return binary(s,item.second,a,b);
        fail(s,"unsupported native binary operator: "+std::string(op));
    }
    void define(const Node& n){
        if(n.children.size()!=1||n.text.empty())fail(n.span,"native methods require plain positional parameters and a body");
        // Do not admit changes to the implicit built-in assumptions used in
        // scalar operator lowering. User functions have ordinary fresh local
        // environments and no explicit receiver or block parameters.
        for(char c:n.text)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='?'||c=='!'))fail(n.span,"unsupported native method name");
        constexpr std::string_view reserved[]={"itself","nil?","to_i","to_int","abs","succ","next","pred","zero?","positive?","negative?","even?","odd?","div","modulo","remainder"};
        for(auto name:reserved)if(n.text==name)fail(n.span,"native method cannot override a scalar primitive");
        for(const auto& param:n.names)if(param.empty()||param.front()=='*'||param.front()=='&')fail(n.span,"native methods do not accept splat or block parameters");
        methods_[n.text]=&n;
    }
    Id call(const Node& n,const std::vector<Id>& args,std::size_t depth){
        auto it=methods_.find(n.text);if(it==methods_.end())fail(n.span,"unknown native local or dynamic method: "+n.text);
        const auto& method=*it->second;
        if(args.size()!=method.names.size())fail(n.span,"incorrect native method arity");
        auto old=std::move(locals_);const auto old_loop=loop_depth_;locals_.clear();loop_depth_=0;
        auto restore=[&]{locals_=std::move(old);loop_depth_=old_loop;};
        try{
            for(std::size_t i=0;i<args.size();++i)if(!locals_.emplace(method.names[i],args[i]).second)fail(n.span,"duplicate native parameter");
            auto value=expression(method.children[0],depth+1);restore();return value;
        }catch(const ReturnSignal& ret){restore();return ret.result;}catch(...){restore();throw;}
    }
    Id expression(const Node& n,std::size_t depth){
        if(depth>limits_.depth)fail(n.span,"native AST nesting budget exceeded");
        if(++visits_>limits_.instructions*8u+1u)fail(n.span,"native AST traversal budget exceeded");
        auto child=[&](std::size_t i)->Id{if(i>=n.children.size())fail(n.span,"malformed AST");return expression(n.children[i],depth+1);};
        auto exact=[&](std::size_t count){if(n.children.size()!=count)fail(n.span,"malformed AST child count");};
        switch(n.kind){
        case Kind::Program:{Id result=literal(n.span,ValueKind::Nil);for(std::size_t i=0;i<n.children.size();++i){
            if(n.children[i].kind==Kind::Def){if(i+1==n.children.size())fail(n.children[i].span,"method definition produces a Symbol; native scalar return unavailable");define(n.children[i]);}
            else result=child(i);
        }return result;}
        case Kind::Block:{Id result=literal(n.span,ValueKind::Nil);for(std::size_t i=0;i<n.children.size();++i)result=child(i);return result;}
        case Kind::Integer:exact(0);return literal(n.span,ValueKind::Integer,parse_integer(n.text,n.span));
        case Kind::Bool:exact(0);if(n.text!="true"&&n.text!="false")fail(n.span,"invalid Boolean literal");return literal(n.span,ValueKind::Boolean,n.text=="true");
        case Kind::Nil:exact(0);return literal(n.span,ValueKind::Nil);
        case Kind::Var:{exact(0);auto it=locals_.find(n.text);if(it==locals_.end())return call(n,{},depth);return it->second;}
        case Kind::Assign:{exact(2);const auto& target=n.children[0];if(target.kind!=Kind::Var||target.text.empty())fail(n.span,"native assignment requires a local variable");
            auto op=n.text;Id value;if(op.empty()||op=="=")value=child(1);else {
                auto it=locals_.find(target.text);if(it==locals_.end())fail(n.span,"compound assignment requires initialized native local");
                auto a=it->second;if(op=="||="||op=="&&="){auto take=op=="||="?!truthy(known_[a]):truthy(known_[a]);value=take?child(1):a;}
                else {if(op.size()<2||op.back()!='=')fail(n.span,"unsupported assignment operator");auto b=child(1);value=operation(n.span,std::string_view(op).substr(0,op.size()-1),a,b);}
            }locals_[target.text]=value;return value;}
        case Kind::Unary:{exact(1);if(n.text=="-"&&n.children[0].kind==Kind::Integer)return literal(n.span,ValueKind::Integer,parse_integer(n.children[0].text,n.span,true));
            auto a=child(0);if(n.text=="+"){if(known_[a].kind!=ValueKind::Integer)fail(n.span,"unary plus requires Integer");return a;}
            if(n.text=="-")return unary(n.span,Op::Neg,a);
            if(n.text=="~")return unary(n.span,Op::BitNot,a);
            if(n.text=="!"||n.text=="not")return unary(n.span,Op::Not,a);
            fail(n.span,"unsupported native unary operator: "+n.text);}
        case Kind::Binary:case Kind::Logical:{exact(2);auto a=child(0);if(n.text=="&&"||n.text=="and")return truthy(known_[a])?child(1):a;
            if(n.text=="||"||n.text=="or")return truthy(known_[a])?a:child(1);
            auto b=child(1);return operation(n.span,n.text,a,b);}
        case Kind::Begin:{exact(1);return child(0);}
        case Kind::Case:{
            if(n.children.size()<3)fail(n.span,"malformed Case AST");
            const bool subjectless=n.text=="subjectless";const auto subject=child(0);
            for(std::size_t i=1;i+1<n.children.size();++i){const auto& arm=n.children[i];
                if(arm.kind!=Kind::When||arm.children.size()<2)fail(arm.span,"malformed When AST");
                for(std::size_t j=0;j+1<arm.children.size();++j){auto test=expression(arm.children[j],depth+1);
                    if(subjectless?truthy(known_[test]):same(known_[subject],known_[test]))return expression(arm.children.back(),depth+1);
                }
            }return child(n.children.size()-1);
        }
        case Kind::Call:{
            if(n.children.empty())fail(n.span,"malformed Call AST");
            if(n.children[0].kind==Kind::Implicit){std::vector<Id> args;for(std::size_t i=1;i<n.children.size();++i)args.push_back(child(i));return call(n,args,depth);}
            auto a=child(0);const auto kind=known_[a].kind;
            if(n.children.size()==1){
                if(n.text=="itself")return a;
                if(n.text=="nil?")return literal(n.span,ValueKind::Boolean,kind==ValueKind::Nil);
                if(kind!=ValueKind::Integer)fail(n.span,"native scalar method requires Integer receiver");
                if(n.text=="to_i"||n.text=="to_int")return a;
                if(n.text=="abs")return known_[a].value<0?unary(n.span,Op::Neg,a):a;
                if(n.text=="succ"||n.text=="next")return binary(n.span,Op::Add,a,literal(n.span,ValueKind::Integer,1));
                if(n.text=="pred")return binary(n.span,Op::Sub,a,literal(n.span,ValueKind::Integer,1));
                if(n.text=="zero?"||n.text=="positive?"||n.text=="negative?")return binary(n.span,n.text=="zero?"?Op::Eq:n.text=="positive?"?Op::Gt:Op::Lt,a,literal(n.span,ValueKind::Integer));
                if(n.text=="even?"||n.text=="odd?"){auto rem=binary(n.span,Op::BitAnd,a,literal(n.span,ValueKind::Integer,1));return binary(n.span,n.text=="even?"?Op::Eq:Op::Ne,rem,literal(n.span,ValueKind::Integer));}
            }
            if(n.children.size()==2&&(n.text=="div"||n.text=="modulo"||n.text=="remainder")){
                auto b=child(1);if(n.text=="div")return binary(n.span,Op::Div,a,b);
                auto rem=binary(n.span,Op::Mod,a,b);
                if(n.text=="remainder"&&known_[rem].value!=0&&((known_[a].value<0)!=(known_[b].value<0)))return binary(n.span,Op::Sub,rem,b);
                return rem;
            }
            fail(n.span,"dynamic or unsupported native method: "+n.text);
        }
        case Kind::If:{if(n.children.size()<2||n.children.size()>3)fail(n.span,"malformed If AST");auto a=child(0);if(truthy(known_[a]))return child(1);return n.children.size()==3?child(2):literal(n.span,ValueKind::Nil);}
        case Kind::While:case Kind::Until:{exact(2);for(;;){auto a=child(0);if(truthy(known_[a])==(n.kind==Kind::Until))break;
                if(++iterations_>limits_.loop_iterations)fail(n.span,"loop cannot be proven within the bounded native unrolling budget");
                ++loop_depth_;try{(void)child(1);}catch(const BreakSignal& signal){--loop_depth_;return signal.result;}catch(const NextSignal&){--loop_depth_;continue;}catch(...){--loop_depth_;throw;}--loop_depth_;
            }return literal(n.span,ValueKind::Nil);}
        case Kind::Return:if(n.children.size()>1)fail(n.span,"multiple return values require the VM");throw ReturnSignal{n.children.empty()?literal(n.span,ValueKind::Nil):child(0)};
        case Kind::Break:if(loop_depth_==0||n.children.size()>1)fail(n.span,"unsupported break");throw BreakSignal{n.children.empty()?literal(n.span,ValueKind::Nil):child(0)};
        case Kind::Next:if(loop_depth_==0||n.children.size()>1)fail(n.span,"unsupported next");if(!n.children.empty())(void)child(0);throw NextSignal{};
        default:fail(n.span,"dynamic or unsupported native AST node: "+std::string(kind_name(n.kind)));
        }
    }
public:
    explicit Lowerer(Limits limits):limits_(limits){if(!limits.instructions||limits.instructions>1000000||limits.depth>1024)throw std::invalid_argument("invalid native compiler limits");}
    IR run(const Node& root){try{ir_.result=expression(root,0);}catch(const ReturnSignal& ret){ir_.result=ret.result;}ir_.result_kind=known_.at(ir_.result).kind;return std::move(ir_);}
};
} // namespace detail
inline IR lower(const Node& root,const Limits& limits={}) {return detail::Lowerer(limits).run(root);}
// Check the public IR independently of lowering, including same-block SSA
// definition order, exact typing, and every arithmetic intermediate.
inline std::vector<Scalar> verify(const IR& ir,const Limits& limits={}) {
    if(ir.instructions.empty()||ir.instructions.size()>limits.instructions||ir.instructions.size()>=no_id||ir.result>=ir.instructions.size())throw std::invalid_argument("invalid native IR size or result");
    std::vector<Scalar> values;values.reserve(ir.instructions.size());
    for(const auto& ins:ir.instructions){auto count=detail::arity(ins.op);auto okay=[&](Id id){return id<values.size();};
        if((count==0&&(ins.left!=no_id||ins.right!=no_id))||(count>=1&&!okay(ins.left))||(count==1&&ins.right!=no_id)||(count==2&&!okay(ins.right))||!detail::scalar_type(ins.type))detail::fail(ins.span,"invalid SSA definition or operand");
        auto val=detail::calculate(ins,count?values[ins.left]:Scalar{},count==2?values[ins.right]:Scalar{});if(val.kind!=ins.type)detail::fail(ins.span,"incorrect SSA result type");values.push_back(val);
    }
    if(values[ir.result].kind!=ir.result_kind)throw std::invalid_argument("incorrect native IR return type");
    return values;
}
inline std::string ssa_name(Id id){return "%v"+std::to_string(id);}
// An explicit, typed one-block ILKERN module. Names and literals are generated
// from verified records; no untrusted string is interpolated into the JSON.
inline std::string emit_ir(const IR& ir,const Limits& limits={}) {
    (void)verify(ir,limits);
    std::string out="{\"schema\":\"lazuli.scalar/1\",\"functions\":[{\"name\":\"lazuli_entry\",\"entry\":\"entry\",\"params\":[],\"blocks\":[{\"name\":\"entry\",\"successors\":[],\"instructions\":[";
    for(Id i=0;i<ir.instructions.size();++i){const auto& ins=ir.instructions[i];if(i)out+=',';
        out+="{\"op\":\""+std::string(op_name(ins.op))+"\",\"result\":\""+ssa_name(i)+"\",\"type\":\""+type_name(ins.type)+"\",\"operands\":[";
        if(ins.left!=no_id)out+="\""+ssa_name(ins.left)+"\"";
        if(ins.right!=no_id)out+=",\""+ssa_name(ins.right)+"\"";
        out+=']';
        if(ins.op==Op::Constant)out+=",\"value\":"+std::to_string(ins.literal);
        out+='}';
    }
    out+="],\"terminator\":{\"op\":\"ret\",\"value\":\""+ssa_name(ir.result)+"\",\"type\":\""+type_name(ir.result_kind)+"\"}}]}]}\n";return out;
}
inline std::string emit_ir(const Node& root,const Limits& limits={}) {return emit_ir(lower(root,limits),limits);}

#ifdef LAZULI_WITH_MLVM
namespace detail {
struct TreeDeleter {void operator()(mlvm_k_value* p)const noexcept {mlvm_k_free(p);}};
using Tree=std::unique_ptr<mlvm_k_value,TreeDeleter>;
inline Tree tree(mlvm_k_value* p){if(!p)throw std::bad_alloc();return Tree{p};}
inline Tree object(){return tree(mlvm_k_new(MLVM_K_OBJECT));} inline Tree array(){return tree(mlvm_k_new(MLVM_K_ARRAY));}
inline Tree str(const std::string& s){return tree(mlvm_k_string(s.c_str()));} inline Tree integer(std::int64_t n){return tree(mlvm_k_integer(n));}
inline void put(mlvm_k_value* p,const char* key,Tree child){if(!mlvm_k_put(p,key,child.release()))throw std::bad_alloc();}
inline void push(mlvm_k_value* p,Tree child){if(!mlvm_k_push(p,child.release()))throw std::bad_alloc();}
inline const mlvm_k_value* get(const mlvm_k_value* p,const char* key){return mlvm_k_get(p,key);}
inline std::string_view string(const mlvm_k_value* p){if(!p||p->kind!=MLVM_K_STRING)throw std::runtime_error("MLVM returned invalid string field");return p->as.string;}
inline std::int64_t number(const mlvm_k_value* p){if(!p||p->kind!=MLVM_K_INTEGER)throw std::runtime_error("MLVM returned invalid integer field");return p->as.integer;}
inline const mlvm_k_value* list(const mlvm_k_value* p){if(!p||p->kind!=MLVM_K_ARRAY)throw std::runtime_error("MLVM returned invalid array field");return p;}
inline const mlvm_k_value* result(const Tree& envelope){
    const auto* r=get(envelope.get(),"result");const auto* status=get(r,"status");
    if(!status||status->kind!=MLVM_K_STRING||std::string_view(status->as.string)!="ok"){
        std::string error="MLVM backend operation failed";const auto* ds=get(r,"diagnostics");
        if(ds&&ds->kind==MLVM_K_ARRAY)for(std::size_t i=0;i<ds->as.array.len;++i){auto* msg=get(ds->as.array.items[i],"message");if(msg&&msg->kind==MLVM_K_STRING)error+=": "+std::string(msg->as.string);}
        throw std::runtime_error(error);
    }return get(r,"value");
}
inline Tree module_tree(const IR& ir){
    auto module=object(),functions=array(),function=object(),blocks=array(),block=object(),instructions=array();
    put(function.get(),"name",str("lazuli_entry"));put(function.get(),"entry",str("entry"));put(function.get(),"params",array());
    put(block.get(),"name",str("entry"));put(block.get(),"successors",array());
    for(Id i=0;i<ir.instructions.size();++i){const auto& ins=ir.instructions[i];auto item=object(),args=array();put(item.get(),"op",str(op_name(ins.op)));
        put(item.get(),"result",str(ssa_name(i)));put(item.get(),"type",str(type_name(ins.type)));if(ins.left!=no_id)push(args.get(),str(ssa_name(ins.left)));if(ins.right!=no_id)push(args.get(),str(ssa_name(ins.right)));
        put(item.get(),"operands",std::move(args));if(ins.op==Op::Constant)put(item.get(),"value",integer(ins.literal));push(instructions.get(),std::move(item));}
    put(block.get(),"instructions",std::move(instructions));auto term=object();put(term.get(),"op",str("ret"));put(term.get(),"value",str(ssa_name(ir.result)));put(term.get(),"type",str(type_name(ir.result_kind)));put(block.get(),"terminator",std::move(term));
    push(blocks.get(),std::move(block));put(function.get(),"blocks",std::move(blocks));push(functions.get(),std::move(function));put(module.get(),"functions",std::move(functions));return module;
}
inline void verify_mlvm(const IR& ir){auto module=module_tree(ir),options=object();put(options.get(),"operation",str("verify_module"));
    auto response=tree(mlvm_ilkern_run("ilkern.verify.ir_verifier",module.get(),options.get()));const auto* report=result(response);const auto* valid=get(report,"valid");
    if(!valid||valid->kind!=MLVM_K_BOOL||!valid->as.boolean){std::string message="MLVM IR verifier rejected Lazuli module";auto ds=get(report,"diagnostics");if(ds&&ds->kind==MLVM_K_ARRAY)for(std::size_t i=0;i<ds->as.array.len;++i){auto m=get(ds->as.array.items[i],"message");if(m&&m->kind==MLVM_K_STRING)message+=": "+std::string(m->as.string);}throw std::runtime_error(message);}}
struct PressureError{};
class Emitter {
    const IR& ir_;const std::vector<Scalar>& values_;Limits limits_;
    std::vector<std::string> instructions_;std::map<std::string,std::size_t> labels_;std::size_t next_label_{};
    void emit(std::string instruction){if(instructions_.size()>=limits_.machine_instructions)throw std::runtime_error("native machine instruction budget exceeded");instructions_.push_back(std::move(instruction));}
    void move(std::string_view dst,std::string_view src){if(dst!=src)emit("mov "+std::string(dst)+", "+std::string(src));}
    void imm(std::string_view dst,std::int64_t n){emit("mov "+std::string(dst)+", "+std::to_string(n));}
    std::string label(){return "LazuliLabel"+std::to_string(next_label_++);}
    void mark(const std::string& name){if(!labels_.emplace(name,instructions_.size()).second)throw std::logic_error("duplicate native label");}
    void compare(std::string_view jcc,std::string_view rhs){auto yes=label(),done=label();emit("cmp rax, "+std::string(rhs));imm("rax",0);emit(std::string(jcc)+" "+yes);emit("jmp "+done);mark(yes);imm("rax",1);mark(done);}
    void operation(Id id,std::string_view rhs={}) {
        const auto& ins=ir_.instructions[id];const auto a=values_[ins.left], b=ins.right==no_id?Scalar{}:values_[ins.right];
        switch(ins.op){case Op::Add:emit("add rax, "+std::string(rhs));break;case Op::Sub:emit("sub rax, "+std::string(rhs));break;
        case Op::Mul:emit("imul rax, "+std::string(rhs));break;case Op::BitAnd:emit("and rax, "+std::string(rhs));break;
        case Op::BitOr:emit("or rax, "+std::string(rhs));break;case Op::BitXor:emit("xor rax, "+std::string(rhs));break;
        case Op::Neg:emit("neg rax");break;case Op::BitNot:emit("not rax");break;
        case Op::Not:if(a.kind==ValueKind::Boolean){imm("rdx",1);emit("xor rax, rdx");}else imm("rax",!truthy(a));break;
        case Op::Eq:case Op::Ne:if(a.kind!=b.kind)imm("rax",ins.op==Op::Ne);else compare(ins.op==Op::Eq?"je":"jne",rhs);break;
        case Op::Lt:compare("jl",rhs);break;case Op::Le:compare("jle",rhs);break;case Op::Gt:compare("jg",rhs);break;case Op::Ge:compare("jge",rhs);break;
        case Op::Cmp:{auto less=label(),greater=label(),done=label();emit("cmp rax, "+std::string(rhs));imm("rax",0);emit("jl "+less);emit("jg "+greater);emit("jmp "+done);mark(less);imm("rax",-1);emit("jmp "+done);mark(greater);imm("rax",1);mark(done);break;}
        case Op::Div:case Op::Mod:{if(a.value==imin&&b.value==-1){imm("rax",0);break;}
            // Sign and floor-adjustment are proved from closed, verified SSA.
            // idiv performs real native computation; its two fault conditions
            // (zero divisor and MIN/-1) have already been excluded.
            imm("rdx",a.value<0?-1:0);emit("idiv "+std::string(rhs));auto r=a.value%b.value;bool adjust=r!=0&&((r<0)!=(b.value<0));
            if(ins.op==Op::Mod){if(adjust)emit("add rdx, "+std::string(rhs));move("rax","rdx");}else if(adjust)emit("dec rax");break;}
        default:throw std::logic_error("unexpected native operation");}
    }
    void allocate(){
        const auto size=ir_.instructions.size();std::vector<bool> live(size);live[ir_.result]=true;
        for(std::size_t i=size;i-->0;)if(live[i]){auto& ins=ir_.instructions[i];if(ins.left!=no_id)live[ins.left]=true;if(ins.right!=no_id)live[ins.right]=true;}
        std::vector<std::size_t> uses(size);++uses[ir_.result];for(std::size_t i=0;i<size;++i)if(live[i]){auto& ins=ir_.instructions[i];if(ins.left!=no_id)++uses[ins.left];if(ins.right!=no_id)++uses[ins.right];}
        constexpr std::array<std::string_view,12> regs={"r8","r9","r10","r11","rdi","rsi","rcx","rbx","r12","r13","r14","r15"};
        std::array<bool,regs.size()> busy{},used{};std::vector<std::size_t> assigned(size,regs.size());
        auto consume=[&](Id id){if(--uses[id]==0)busy[assigned[id]]=false;};
        for(Id id=0;id<size;++id)if(live[id]){const auto& ins=ir_.instructions[id];
            if(ins.op==Op::Constant)imm("rax",ins.literal);else{move("rax",regs[assigned[ins.left]]);operation(id,ins.right==no_id?std::string_view{}:regs[assigned[ins.right]]);
                consume(ins.left);if(ins.right!=no_id)consume(ins.right);}
            std::size_t place=0;while(place<regs.size()&&busy[place])++place;if(place==regs.size())throw PressureError{};busy[place]=used[place]=true;assigned[id]=place;move(regs[place],"rax");
        }
        move("rax",regs[assigned[ir_.result]]);
        // Prepend and append matching saves for exactly the used callee-saved
        // registers. This leaf function makes no calls; stack alignment is
        // unchanged at the ABI boundary.
        std::vector<std::string> prefix;for(std::size_t i=7;i<regs.size();++i)if(used[i])prefix.push_back("push "+std::string(regs[i]));
        for(std::size_t i=regs.size();i-->7;)if(used[i])emit("pop "+std::string(regs[i]));
        for(auto& item:labels_)item.second+=prefix.size();
        instructions_.insert(instructions_.begin(),prefix.begin(),prefix.end());if(instructions_.size()>=limits_.machine_instructions)throw std::runtime_error("native machine instruction budget exceeded");
    }
    // Register-pressure fallback: recompute pure DAG nodes in a bounded
    // depth-first stack evaluation. The IR proves expressions cannot trap.
    void stack(Id id,std::size_t depth){if(depth>limits_.depth)throw std::runtime_error("native spill expression depth exceeded");auto& ins=ir_.instructions[id];
        if(ins.op==Op::Constant){imm("rax",ins.literal);return;}stack(ins.left,depth+1);
        if(ins.right==no_id){operation(id);return;}emit("push rax");stack(ins.right,depth+1);move("r10","rax");emit("pop rax");operation(id,"r10");}
public:
    Emitter(const IR& ir,const std::vector<Scalar>& values,Limits limits):ir_(ir),values_(values),limits_(limits){}
    std::pair<std::vector<std::string>,std::map<std::string,std::size_t>> run(){try{allocate();}catch(const PressureError&){instructions_.clear();labels_.clear();next_label_=0;stack(ir_.result,0);}emit("ret");return {std::move(instructions_),std::move(labels_)};}
};
inline std::vector<std::uint8_t> encode(const std::vector<std::string>& instructions,const std::map<std::string,std::size_t>& labels){
    auto payload=object(),options=object(),ops=array();for(auto& x:instructions)push(ops.get(),str(x));put(payload.get(),"instructions",std::move(ops));put(options.get(),"operation",str("encode_x86"));
    auto response=tree(mlvm_bekern_run("bekern.arch.amd64_encoding",payload.get(),options.get()));const auto* value=result(response);
    auto* bytes=list(get(value,"bytes"));auto* items=list(get(value,"instructions"));if(items->as.array.len!=instructions.size())throw std::runtime_error("MLVM instruction count mismatch");
    std::vector<std::uint8_t> out;out.reserve(bytes->as.array.len);for(std::size_t i=0;i<bytes->as.array.len;++i){auto n=number(bytes->as.array.items[i]);if(n<0||n>255)throw std::runtime_error("MLVM returned invalid machine byte");out.push_back(static_cast<std::uint8_t>(n));}
    std::vector<std::size_t> offsets{0};for(std::size_t i=0;i<instructions.size();++i){auto n=number(get(items->as.array.items[i],"size"));if(n<=0||n>15||static_cast<std::size_t>(n)>out.size()-offsets.back())throw std::runtime_error("MLVM returned invalid x86 instruction length");offsets.push_back(offsets.back()+static_cast<std::size_t>(n));}
    if(offsets.back()!=out.size()||out.empty())throw std::runtime_error("MLVM machine image size mismatch");
    auto* reloc=list(get(value,"relocations"));std::map<std::size_t,bool> patched;
    for(std::size_t i=0;i<reloc->as.array.len;++i){auto* item=reloc->as.array.items[i];auto it=labels.find(std::string(string(get(item,"symbol"))));auto at=number(get(item,"offset"));
        if(string(get(item,"type"))!="pc32"||number(get(item,"addend"))!=-4||it==labels.end()||it->second>=offsets.size()||at<0||out.size()<4||static_cast<std::uint64_t>(at)>out.size()-4)throw std::runtime_error("invalid or unresolved MLVM relocation");
        auto off=static_cast<std::size_t>(at);for(unsigned j=0;j<4;++j)if(out[off+j]!=0||!patched.emplace(off+j,true).second)throw std::runtime_error("overlapping or pre-populated MLVM fixup");
        auto delta=static_cast<std::int64_t>(offsets[it->second])-at-4;if(delta<std::numeric_limits<std::int32_t>::min()||delta>std::numeric_limits<std::int32_t>::max())throw std::runtime_error("MLVM relative branch out of range");
        auto u=static_cast<std::uint32_t>(delta);for(unsigned j=0;j<4;++j)out[off+j]=static_cast<std::uint8_t>(u>>(j*8));
    }return out;
}
} // namespace detail
class Artifact {
    Artifact(std::vector<std::uint8_t> data,ValueKind kind,std::int64_t expected,std::vector<std::string> listing,std::string module):bytes(std::move(data)),result_kind(kind),proof_value(expected),instructions(std::move(listing)),mlvm_ir(std::move(module)){}
    friend Artifact compile(const IR&,const Limits&);
public:
    const std::vector<std::uint8_t> bytes;
    const ValueKind result_kind;
    const std::int64_t proof_value;
    const std::vector<std::string> instructions;
    const std::string mlvm_ir;
};
inline Artifact compile(const IR& ir,const Limits& limits={}) {
    auto values=verify(ir,limits);detail::verify_mlvm(ir);auto plan=detail::Emitter(ir,values,limits).run();auto bytes=detail::encode(plan.first,plan.second);
    return Artifact(std::move(bytes),ir.result_kind,values[ir.result].value,std::move(plan.first),emit_ir(ir,limits));
}
inline Artifact compile(const Node& root,const Limits& limits={}) {return compile(lower(root,limits),limits);}
inline std::int64_t execute(const Artifact& artifact) {
#if (defined(__unix__) || defined(__APPLE__)) && defined(__x86_64__)
    // Only compiler-produced, immutable Artifact values are accepted. There
    // is deliberately no API to execute arbitrary serialized byte strings.
    if(artifact.bytes.empty())throw std::runtime_error("empty machine image");
    auto size=artifact.bytes.size();void* mem=mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(mem==MAP_FAILED)throw std::runtime_error("mmap for native code failed");
    struct Mapping {void* ptr;std::size_t size;~Mapping(){munmap(ptr,size);}} mapping{mem,size};
    std::memcpy(mem,artifact.bytes.data(),size);if(mprotect(mem,size,PROT_READ|PROT_EXEC)!=0)throw std::runtime_error("mprotect on native code failed");
#if defined(__GNUC__) || defined(__clang__)
    __builtin___clear_cache(static_cast<char*>(mem),static_cast<char*>(mem)+size);
#endif
    using Entry=std::int64_t(*)();Entry entry{};static_assert(sizeof entry==sizeof mem,"unsupported executable pointer ABI");std::memcpy(&entry,&mem,sizeof entry);
    auto value=entry();if(value!=artifact.proof_value)throw std::runtime_error("MLVM native result disagrees with checked scalar proof");return value;
#else
    (void)artifact;throw std::runtime_error("native execution requires a POSIX x86_64 System V host");
#endif
}
inline void write_bytes(const std::vector<std::uint8_t>& bytes,const std::filesystem::path& path) {
    std::ofstream output(path,std::ios::binary|std::ios::trunc);if(!output)throw std::runtime_error("cannot create native artifact");
    output.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));output.close();if(!output)throw std::runtime_error("cannot write native artifact");
}
inline void write_binary(const Artifact& artifact,const std::filesystem::path& path){write_bytes(artifact.bytes,path);}
// Container writer for BEKERN's already-encoded, relocation-resolved text.
// No host assembler or external tool is invoked. ELF64 little-endian ET_REL,
// exported symbol int64_t lazuli_entry(void), nonexecutable GNU stack note.
inline std::vector<std::uint8_t> emit_object(const Artifact& artifact){
    using Bytes=std::vector<std::uint8_t>;Bytes out(64,0);
    auto append=[&](std::uint64_t n,unsigned count){for(unsigned i=0;i<count;++i)out.push_back(static_cast<std::uint8_t>(n>>(i*8)));};
    auto set=[&](std::size_t at,std::uint64_t n,unsigned count){for(unsigned i=0;i<count;++i)out.at(at+i)=static_cast<std::uint8_t>(n>>(i*8));};
    auto align=[&](std::size_t n){while(out.size()%n)out.push_back(0);};
    auto add_string=[&](std::string_view s){out.insert(out.end(),s.begin(),s.end());out.push_back(0);};
    align(16);const auto text=out.size();out.insert(out.end(),artifact.bytes.begin(),artifact.bytes.end());
    align(8);const auto symtab=out.size();out.resize(out.size()+24,0); // null
    append(0,4);append(3,1);append(0,1);append(1,2);append(0,8);append(0,8); // local section
    append(1,4);append(0x12,1);append(0,1);append(1,2);append(0,8);append(artifact.bytes.size(),8); // global function
    auto strtab=out.size();out.push_back(0);add_string("lazuli_entry");auto strsize=out.size()-strtab;
    const auto shstr=out.size();out.push_back(0);std::array<std::size_t,5> names{};std::array<std::string_view,5> strings={".text",".symtab",".strtab",".shstrtab",".note.GNU-stack"};
    for(std::size_t i=0;i<names.size();++i){names[i]=out.size()-shstr;add_string(strings[i]);}const auto shstrsize=out.size()-shstr;
    align(8);const auto sections=out.size();out.resize(out.size()+64,0);
    auto section=[&](std::size_t name,std::uint32_t type,std::uint64_t flags,std::size_t offset,std::size_t size,std::uint32_t link,std::uint32_t info,std::size_t alignment,std::size_t entsize){append(name,4);append(type,4);append(flags,8);append(0,8);append(offset,8);append(size,8);append(link,4);append(info,4);append(alignment,8);append(entsize,8);};
    section(names[0],1,6,text,artifact.bytes.size(),0,0,16,0);section(names[1],2,0,symtab,72,3,2,8,24);section(names[2],3,0,strtab,strsize,0,0,1,0);section(names[3],3,0,shstr,shstrsize,0,0,1,0);section(names[4],1,0,sections,0,0,0,1,0);
    out[0]=0x7f;out[1]='E';out[2]='L';out[3]='F';out[4]=2;out[5]=1;out[6]=1;
    set(16,1,2);set(18,62,2);set(20,1,4);set(40,sections,8);set(52,64,2);set(58,64,2);set(60,6,2);set(62,4,2);return out;
}
inline void write_object(const Artifact& artifact,const std::filesystem::path& path){write_bytes(emit_object(artifact),path);}
#endif // LAZULI_WITH_MLVM
} // namespace lazuli::native
#endif
