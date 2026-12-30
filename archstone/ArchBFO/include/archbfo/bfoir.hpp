#pragma once
#include "descriptor.hpp"
#include <sstream>
namespace archbfo {
namespace detail {
struct Encoder {
    Bytes out{'B','F','O','I','R',1,'\r','\n'};
    void u(U x){for(unsigned n=0;n<8;++n)out.push_back(std::uint8_t(x>>(n*8)));}
    void s(std::string_view x){u(x.size());out.insert(out.end(),x.begin(),x.end());}
    template<class V,class F> void vec(const V& v,F f){u(v.size());for(auto& x:v)f(x);}
    void expr(const Expr& e){s(e.op);u(e.literal);vec(e.args,[&](auto& x){expr(x);});}
    void expressions(const std::vector<Expr>& x){vec(x,[&](auto& e){expr(e);});}
};
struct Decoder {
    View v;U pos=8,budget;
    U u(){auto x=read(v,pos,8,Endian::little);pos+=8;return x;}
    std::string s(){U n=u();require(n<=budget,"BFOIR string budget");budget-=n;auto x=as_text(slice(v,pos,n));pos+=n;return x;}
    U count(){auto n=u();require(n<=budget&&n<=(v.size()-pos)/8,"BFOIR count limit");budget-=n;return n;}
    template<class T,class F> std::vector<T> vec(F f){U n=count();std::vector<T> out;for(U i=0;i<n;++i)out.push_back(f());return out;}
    Expr expr(unsigned depth=0){require(depth<128,"BFOIR depth");Expr x;x.op=s();x.literal=u();x.args=vec<Expr>([&]{return expr(depth+1);});return x;}
    std::vector<Expr> expressions(){return vec<Expr>([&]{return expr();});}
    unsigned small(U max){auto n=u();require(n<=max,"BFOIR integer out of range");return unsigned(n);}
};
}
inline Bytes encode_bfoir(const Descriptor& d,Limits l={}){
    validate(d);detail::Encoder w;w.s(d.name);w.u(d.endian==Endian::big);w.u(d.bits);w.u(d.fallback);
    w.expressions(d.probes);w.expressions(d.checks);
    w.vec(d.variables,[&](auto& x){w.s(x.first);w.expr(x.second);});
    w.vec(d.records,[&](auto& r){w.s(r.name);w.u(r.size);w.vec(r.fields,[&](auto& f){w.s(f.name);w.u(f.width);w.u(f.offset);});});
    w.vec(d.tables,[&](auto& t){w.s(t.name);w.s(t.record);w.s(t.parent);w.expr(t.offset);w.expr(t.count);w.expr(t.stride);w.expr(t.when);w.u(t.until);w.u(unsigned(t.role));w.expressions(t.checks);w.vec(t.maps,[&](auto& m){w.s(m.key);w.u(m.string);w.expressions(m.args);});});
    w.vec(d.layouts,[&](auto& x){w.s(x.name);w.vec(x.steps,[&](auto& s){w.u(unsigned(s.kind));w.s(s.name);w.expr(s.a);w.expr(s.b);w.expr(s.c);w.u(s.width);});});
    w.vec(d.relocations,[&](auto& r){w.s(r.name);w.u(r.machine);w.u(r.id);w.u(r.width);w.u(r.sign);w.u(r.s+1);w.u(r.a+1);w.u(r.p+1);});
    require(w.out.size()<=l.descriptor,"BFOIR size limit");return std::move(w.out);
}
inline Descriptor decode_bfoir(View v,Limits l={}){
    constexpr std::array<std::uint8_t,8> magic{'B','F','O','I','R',1,'\r','\n'};
    require(v.size()>=magic.size()&&v.size()<=l.descriptor&&std::equal(magic.begin(),magic.end(),v.begin()),"invalid BFOIR framing");
    detail::Decoder r{v,8,l.descriptor};Descriptor d;
    d.name=r.s();d.endian=r.small(1)?Endian::big:Endian::little;d.bits=r.small(64);d.fallback=r.small(1)!=0;
    d.probes=r.expressions();d.checks=r.expressions();
    d.variables=r.vec<std::pair<std::string,Expr>>([&]{auto key=r.s();auto expr=r.expr();return std::make_pair(std::move(key),std::move(expr));});
    d.records=r.vec<Record>([&]{Record x;x.name=r.s();x.size=r.u();x.fields=r.vec<Field>([&]{Field f;f.name=r.s();f.width=r.small(8);f.offset=r.u();return f;});return x;});
    d.tables=r.vec<Table>([&]{Table t;t.name=r.s();t.record=r.s();t.parent=r.s();t.offset=r.expr();t.count=r.expr();t.stride=r.expr();t.when=r.expr();t.until=r.small(1)!=0;t.role=Role(r.small(unsigned(Role::member)));t.checks=r.expressions();t.maps=r.vec<Mapping>([&]{Mapping m;m.key=r.s();m.string=r.small(3);m.args=r.expressions();return m;});return t;});
    d.layouts=r.vec<LayoutRecipe>([&]{LayoutRecipe x;x.name=r.s();x.steps=r.vec<LayoutStep>([&]{LayoutStep s;s.kind=LayoutStep::Kind(r.small(2));s.name=r.s();s.a=r.expr();s.b=r.expr();s.c=r.expr();s.width=r.small(8);return s;});return x;});
    d.relocations=r.vec<Reloc>([&]{Reloc x;x.name=r.s();x.machine=r.u();x.id=r.u();x.width=r.small(8);x.sign=r.small(1)!=0;x.s=int(r.small(2))-1;x.a=int(r.small(2))-1;x.p=int(r.small(2))-1;return x;});
    require(r.pos==v.size(),"trailing BFOIR data");validate(d);return d;
}
inline Descriptor load_descriptor(const std::filesystem::path& path,Limits l={}){
    auto b=load_file(path,l.descriptor);
    return path.extension()==".bfoir"?decode_bfoir(b,l):compile(as_text(b),l);
}
inline std::string generate_header(const Descriptor& d,std::string_view name="descriptor"){
    require(!name.empty()&&(std::isalpha(static_cast<unsigned char>(name[0]))||name[0]=='_'),"invalid native identifier");
    for(unsigned char c:name)require(std::isalnum(c)||c=='_',"invalid native identifier");
    auto bytes=encode_bfoir(d);std::ostringstream o;
    o<<"#pragma once\n#include <archbfo/bfoir.hpp>\nnamespace archbfo_generated {\ninline archbfo::Descriptor "<<name<<"() {\n  static constexpr std::uint8_t data[] = {";
    for(std::size_t i=0;i<bytes.size();++i){if(i%24==0)o<<"\n  ";o<<unsigned(bytes[i])<<',';}
    o<<"\n  };\n  return archbfo::decode_bfoir(data);\n}\n}\n";return o.str();
}
}
