#ifndef LAZULI_NUMERIC_HPP
#define LAZULI_NUMERIC_HPP
#include "runtime.hpp"
#include <cmath>
namespace lazuli {
namespace numeric_detail {
using Args=std::vector<Value>;
inline Value iv(BigInt v){return Value::integer(std::move(v));}
inline BigInt gcd(NativeContext& c,BigInt a,BigInt b) {
    a=a.abs();b=b.abs();while(!b.is_zero()){c.tick();auto m=a%b;a=std::move(b);b=std::move(m);}return a;
}
inline void limit(NativeContext& c,const BigInt& n){if(n.bit_length()>c.limits().max_integer_bits)throw Error("integer bit limit exceeded","RangeError");}
inline Value rational(NativeContext& c,BigInt n,BigInt d){
    if(d.is_zero())throw Error("divided by 0","ZeroDivisionError");
    limit(c,n);limit(c,d);if(d.negative()){n=-n;d=-d;}
    auto g=gcd(c,n,d);n/=g;d/=g;
    auto v=make_object(ObjectKind::Rational,"Rational");v.ptr()->first=iv(std::move(n));v.ptr()->last=iv(std::move(d));v.freeze();return v;
}
inline std::pair<BigInt,BigInt> exact(const Value& v){
    auto fraction=value_detail::ratio(v);if(!fraction)throw Error("not a finite real number","TypeError");return std::move(*fraction);
}
inline Value rationalize(NativeContext& c,const Args& args){
    arity(args,1,2);
    auto numerator=exact(args[0]);auto denominator=args.size()==2?exact(args[1]):std::pair{BigInt(1),BigInt(1)};
    return rational(c,numerator.first*denominator.second,numerator.second*denominator.first);
}
inline bool real(const Value& v){return v.is_int()||v.is_float()||v.is_rational();}
inline Value real_op(NativeContext& c,const Value& x,std::string_view op,const Value& y){
    if(!real(x)||!real(y))throw Error("expected real numeric components","TypeError");
    if(x.is_float()||y.is_float()){
        auto a=x.as_double(),b=y.as_double();
        if(op=="+")return Value(a+b);if(op=="-")return Value(a-b);
        if(op=="*")return Value(a*b);if(op=="/")return Value(a/b);
    }
    auto [a,b]=exact(x);auto [d,e]=exact(y);
    if(op=="+")return rational(c,a*e+d*b,b*e);
    if(op=="-")return rational(c,a*e-d*b,b*e);
    if(op=="*")return rational(c,a*d,b*e);
    if(op=="/")return rational(c,a*e,b*d);
    throw Error("unknown numeric operation");
}
inline Value simplify(const Value& v){return v.is_rational()&&v.ptr()->last.as_bigint()==BigInt(1)?v.ptr()->first:v;}
inline Value complex(Value re,Value im){
    if(!real(re)||!real(im))throw Error("not a real numeric component","TypeError");
    auto v=make_object(ObjectKind::Complex,"Complex");v.ptr()->first=std::move(re);v.ptr()->last=std::move(im);v.freeze();return v;
}
inline Value complexify(const Value& v){return v.is_complex()?v:complex(v,Value(0));}
inline Value complex_op(NativeContext& c,const Value& lhs,std::string_view op,const Value& rhs){
    auto a=complexify(lhs),b=complexify(rhs);
    auto x=a.ptr()->first,y=a.ptr()->last,p=b.ptr()->first,q=b.ptr()->last;
    auto ar=[&](const Value& l,std::string_view operation,const Value& r){return simplify(real_op(c,l,operation,r));};
    if(op=="+"||op=="-")return complex(ar(x,op,p),ar(y,op,q));
    if(op=="*")return complex(ar(ar(x,"*",p),"-",ar(y,"*",q)),ar(ar(x,"*",q),"+",ar(y,"*",p)));
    if(op=="/"){
        auto d=ar(ar(p,"*",p),"+",ar(q,"*",q));
        return complex(ar(ar(ar(x,"*",p),"+",ar(y,"*",q)),"/",d),ar(ar(ar(y,"*",p),"-",ar(x,"*",q)),"/",d));
    }
    throw Error("unsupported Complex operation","TypeError");
}
// Matrix/Vector retain immutable row/element arrays but share Ruby scalar objects.
inline Value matrix(NativeContext& c,const Args& rows,std::optional<std::size_t> columns={}){
    std::size_t width=columns.value_or(rows.empty()?0:rows.front().array_items().size());
    if(rows.size()>c.limits().max_collection||width>c.limits().max_collection||(!rows.empty()&&width>c.limits().max_collection/rows.size()))
        throw Error("matrix size exceeds limit","RangeError");
    Value::Array owned;
    for(auto& row:rows){if(!row.is_array()||row.array_items().size()!=width)throw Error("row size mismatch","ArgumentError");auto r=Value::array(row.array_items());r.freeze();owned.push_back(std::move(r));}
    auto v=Value::instance("Matrix");v.ptr()->items=std::move(owned);v.ptr()->first=Value(static_cast<std::int64_t>(width));v.freeze();return v;
}
inline std::size_t dim(const Value& v){auto n=v.as_int();if(n<0||n>100000)throw Error("invalid dimension","ArgumentError");return static_cast<std::size_t>(n);}
inline std::optional<std::size_t> index(std::int64_t i,std::size_t n){if(i<0){if(i<-static_cast<std::int64_t>(n))return {};i+=static_cast<std::int64_t>(n);}if(i<0||static_cast<std::size_t>(i)>=n)return {};return static_cast<std::size_t>(i);}
inline std::size_t width(const Value& m){return static_cast<std::size_t>(m.ptr()->first.as_int());}
inline Value vector_value(NativeContext& c,Args values){if(values.size()>c.limits().max_collection)throw Error("vector size exceeds limit","RangeError");auto v=Value::instance("Vector");v.ptr()->items=std::move(values);v.freeze();return v;}
inline Value matrix_get(const Value& m,std::size_t r,std::size_t c){return m.ptr()->items[r].array_items()[c];}
inline Value matrix_binary(NativeContext& c,const Value& a,const Value& b,std::string_view op){
    auto h=a.ptr()->items.size(),w=width(a);
    bool other=b.class_name()=="Matrix";
    if(op=="*"&&other){
        if(w!=b.ptr()->items.size())throw Error("dimension mismatch","ArgumentError");
        auto cols=width(b);if(h&&cols>c.limits().max_collection/h)throw Error("matrix size bound","RangeError");
        Args rows;
        for(std::size_t i=0;i<h;++i){Args row;for(std::size_t j=0;j<cols;++j){Value sum(0);for(std::size_t k=0;k<w;++k){c.tick();sum=c.invoke(sum,"+",{c.invoke(matrix_get(a,i,k),"*",{matrix_get(b,k,j)})});}row.push_back(sum);}rows.push_back(Value::array(std::move(row)));}
        return matrix(c,rows,cols);
    }
    if(!other&&op!="*")throw Error("expected Matrix operand","TypeError");
    if(other&&(h!=b.ptr()->items.size()||w!=width(b)))throw Error("dimension mismatch","ArgumentError");
    Args rows;
    for(std::size_t i=0;i<h;++i){Args row;for(std::size_t j=0;j<w;++j){c.tick();row.push_back(c.invoke(matrix_get(a,i,j),op,{other?matrix_get(b,i,j):b}));}rows.push_back(Value::array(std::move(row)));}
    return matrix(c,rows,w);
}
inline Value determinant(NativeContext& c,const Value& self){
    auto n=self.ptr()->items.size();if(n!=width(self))throw Error("not square","ArgumentError");
    if(n>64)throw Error("determinant dimension limit","RangeError");
    if(n==0)return Value(1);
    // Fraction-free Bareiss elimination, exact rationals for non-integers.
    std::vector<std::vector<Value>> a(n);
    for(std::size_t i=0;i<n;++i)for(std::size_t j=0;j<n;++j)a[i].push_back(matrix_get(self,i,j));
    Value prev(1);int sign=1;
    for(std::size_t k=0;k+1<n;++k){
        std::size_t pivot=k;
        while(pivot<n&&a[pivot][k].equal(Value(0)))++pivot;
        if(pivot==n)return Value(0);
        if(pivot!=k){std::swap(a[pivot],a[k]);sign=-sign;}
        for(std::size_t i=k+1;i<n;++i)for(std::size_t j=k+1;j<n;++j){
            c.tick();auto p=c.invoke(a[k][k],"*",{a[i][j]});auto q=c.invoke(a[i][k],"*",{a[k][j]});
            auto numerator=c.invoke(p,"-",{q});a[i][j]=k?c.invoke(numerator,"/",{prev}):numerator;
        }
        prev=a[k][k];
    }
    return sign<0?c.invoke(a[n-1][n-1],"-@",{}):a[n-1][n-1];
}
inline void load_matrix(Registry& r){
    r.constant("Matrix",Value::class_ref("Matrix"));r.constant("Vector",Value::class_ref("Vector"));
    r.method("Class:Matrix","[]",[](NativeContext& c,const Value&,const Args& a,const Value&){return matrix(c,a);});
    r.method("Class:Matrix","rows",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,2);if(!a[0].is_array())throw Error("expected rows Array","TypeError");return matrix(c,a[0].array_items());});
    auto sized=[](NativeContext& c,const Args& a,bool identity){
        arity(a,1,identity?1:2);auto h=dim(a[0]),w=a.size()==2?dim(a[1]):h;
        if(h&&w>c.limits().max_collection/h)throw Error("matrix size exceeds limit","RangeError");
        Args rows;for(std::size_t i=0;i<h;++i){Args row;for(std::size_t j=0;j<w;++j){c.tick();row.emplace_back(identity&&i==j?1:0);}rows.push_back(Value::array(std::move(row)));}return matrix(c,rows,w);
    };
    r.method("Class:Matrix","identity",[sized](NativeContext& c,const Value&,const Args& a,const Value&){return sized(c,a,true);});
    r.method("Class:Matrix","zero",[sized](NativeContext& c,const Value&,const Args& a,const Value&){return sized(c,a,false);});
    r.method("Matrix","row_count",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(static_cast<std::int64_t>(s.ptr()->items.size()));});
    r.method("Matrix","column_count",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(static_cast<std::int64_t>(width(s)));});
    r.method("Matrix","[]",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,2,2);auto i=index(a[0].as_int(),s.ptr()->items.size()),j=index(a[1].as_int(),width(s));return i&&j?matrix_get(s,*i,*j):Value{};});
    r.method("Matrix","to_a",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);Args rows;for(auto& row:s.ptr()->items)rows.push_back(Value::array(row.array_items()));return Value::array(rows);});
    r.method("Matrix","transpose",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);Args rows;for(std::size_t j=0;j<width(s);++j){Args row;for(std::size_t i=0;i<s.ptr()->items.size();++i){c.tick();row.push_back(matrix_get(s,i,j));}rows.push_back(Value::array(row));}return matrix(c,rows,s.ptr()->items.size());});
    for(auto op:{"+","-","*"})r.method("Matrix",op,[op](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,1,1);return matrix_binary(c,s,a[0],op);});
    r.method("Matrix","determinant",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);return determinant(c,s);});
    r.method("Matrix","det",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);return determinant(c,s);});
    r.method("Class:Vector","[]",[](NativeContext& c,const Value&,const Args& a,const Value&){return vector_value(c,a);});
    r.method("Class:Vector","elements",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,2);if(!a[0].is_array())throw Error("expected Array","TypeError");return vector_value(c,a[0].array_items());});
    r.method("Vector","[]",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,1,1);auto i=index(a[0].as_int(),s.ptr()->items.size());return i?s.ptr()->items[*i]:Value{};});
    r.method("Vector","size",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(static_cast<std::int64_t>(s.ptr()->items.size()));});
    r.method("Vector","to_a",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value::array(s.ptr()->items);});
    for(auto op:{"+","-","*"})r.method("Vector",op,[op](NativeContext& c,const Value& s,const Args& a,const Value&){
        arity(a,1,1);bool v=a[0].class_name()=="Vector";auto& x=s.ptr()->items;
        if((!v&&std::string_view(op)!="*")||(v&&a[0].ptr()->items.size()!=x.size()))throw Error("dimension mismatch","ArgumentError");
        if(v&&std::string_view(op)=="*")throw Error("Vector#* scalar profile; use inner_product","TypeError");
        Args out;for(std::size_t i=0;i<x.size();++i){c.tick();out.push_back(c.invoke(x[i],op,{v?a[0].ptr()->items[i]:a[0]}));}return vector_value(c,out);
    });
    r.method("Vector","inner_product",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,1,1);if(a[0].class_name()!="Vector"||a[0].ptr()->items.size()!=s.ptr()->items.size())throw Error("dimension mismatch","ArgumentError");Value out(0);for(std::size_t i=0;i<s.ptr()->items.size();++i){c.tick();out=c.invoke(out,"+",{c.invoke(s.ptr()->items[i],"*",{a[0].ptr()->items[i]})});}return out;});
}
inline void load_ostruct(Registry& r){
    r.constant("OpenStruct",Value::class_ref("OpenStruct"));
    r.method("Class:OpenStruct","new",[](NativeContext& c,const Value&,const Args& a,const Value&){
        arity(a,0,1);auto s=Value::instance("OpenStruct");
        if(!a.empty()&&!a[0].is_nil()){
            if(!a[0].is_hash())throw Error("expected Hash","TypeError");
            for(auto& [key,v]:a[0].hash_items()){c.tick();if(!key.is_symbol()&&!key.is_string())throw Error("expected String or Symbol key","TypeError");s.ptr()->ivars[key.as_string()]=v;}
        }return s;
    });
    r.method("OpenStruct","method_missing",[](NativeContext&,const Value& s,const Args& a,const Value&){
        if(a.empty())throw Error("missing method name","ArgumentError");
        auto name=a[0].as_string();
        if(name.ends_with("=")){arity(a,2,2);if(s.frozen())throw Error("can't modify frozen OpenStruct","FrozenError");name.pop_back();s.ptr()->ivars[name]=a[1];return a[1];}
        arity(a,1,1);auto at=s.ptr()->ivars.find(name);return at==s.ptr()->ivars.end()?Value{}:at->second;
    });
    r.method("OpenStruct","to_h",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);auto h=Value::hash();for(auto& [k,v]:s.ptr()->ivars)hash_set(h,Value::symbol(k),v);return h;});
    r.method("OpenStruct","[]",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,1,1);auto i=s.ptr()->ivars.find(a[0].as_string());return i==s.ptr()->ivars.end()?Value{}:i->second;});
    r.method("OpenStruct","[]=",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,2,2);if(s.frozen())throw Error("can't modify frozen OpenStruct","FrozenError");s.ptr()->ivars[a[0].as_string()]=a[1];return a[1];});
}
}
inline void install_numeric(Registry& r){
    using namespace numeric_detail;
    r.constant("Rational",Value::class_ref("Rational"));r.constant("Complex",Value::class_ref("Complex"));
    r.global("Rational",[](NativeContext& c,const Value&,const Args& a,const Value&){return rationalize(c,a);});
    r.global("Complex",[](NativeContext&,const Value&,const Args& a,const Value&){arity(a,1,2);return a.size()==1&&a[0].is_complex()?a[0]:complex(a[0],a.size()==2?a[1]:Value(0));});
    for(auto cls:{"Rational","Complex"}){
        for(auto name:{"inspect","to_s"})r.method(cls,name,[name](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value::string(std::string_view(name)=="inspect"?s.inspect():s.to_s());});
        for(auto name:{"==","eql?"})r.method(cls,name,[name](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,1,1);return Value(std::string_view(name)=="=="?s.equal(a[0]):s.eql(a[0]));});
    }
    for(auto op:{"+","-","*","/"})r.method("Rational",op,[op](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,1,1);if(a[0].is_complex())return complex_op(c,s,op,a[0]);return real_op(c,s,op,a[0]);});
    r.method("Rational","numerator",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return s.ptr()->first;});
    r.method("Rational","denominator",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return s.ptr()->last;});
    r.method("Rational","to_f",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(s.as_double());});
    r.method("Rational","to_i",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);auto n=s.ptr()->first.as_bigint(),d=s.ptr()->last.as_bigint();auto q=n.abs()/d;return iv(n.negative()?-q:q);});
    r.method("Rational","floor",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return iv(s.ptr()->first.as_bigint()/s.ptr()->last.as_bigint());});
    r.method("Rational","ceil",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return iv(-((-s.ptr()->first.as_bigint())/s.ptr()->last.as_bigint()));});
    r.method("Rational","-@",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);return rational(c,-s.ptr()->first.as_bigint(),s.ptr()->last.as_bigint());});
    r.method("Rational","+@",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return s;});
    for(auto op:{"<=>","<","<=",">",">="})r.method("Rational",op,[op](NativeContext&,const Value& s,const Args& a,const Value&){
        arity(a,1,1);auto x=exact(s),y=exact(a[0]);auto cmp=compare(x.first*y.second,y.first*x.second);std::string_view name=op;
        if(name=="<=>")return Value(cmp);return Value(name=="<"?cmp<0:name=="<="?cmp<=0:name==">"?cmp>0:cmp>=0);
    });
    r.method("Rational","abs",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);return rational(c,s.ptr()->first.as_bigint().abs(),s.ptr()->last.as_bigint());});
    r.method("Rational","zero?",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(s.ptr()->first.as_bigint().is_zero());});
    for(auto op:{"+","-","*","/"})r.method("Complex",op,[op](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,1,1);return complex_op(c,s,op,a[0]);});
    r.method("Complex","real",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return s.ptr()->first;});
    for(auto name:{"imag","imaginary"})r.method("Complex",name,[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return s.ptr()->last;});
    for(auto name:{"conj","conjugate"})r.method("Complex",name,[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);return complex(s.ptr()->first,simplify(real_op(c,Value(0),"-",s.ptr()->last)));});
    r.method("Complex","abs",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(std::hypot(s.ptr()->first.as_double(),s.ptr()->last.as_double()));});
    r.feature("matrix",load_matrix);r.feature("ostruct",load_ostruct);
    // Modern Ruby has these classes built in; require historically named
    // features is also accepted without redefining their constants.
    r.feature("rational",[](Registry&){});r.feature("complex",[](Registry&){});
}
}
#endif
