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
    validate(d);detail::Encoder w;
    bool extended=false;for(auto& x:d.relocations)extended|=x.field!=RelocField::plain||x.bias||x.instruction;
    if(extended)w.out[5]=2;
    w.s(d.name);w.u(d.endian==Endian::big);w.u(d.bits);w.u(d.fallback);
    w.expressions(d.probes);w.expressions(d.checks);
    w.vec(d.variables,[&](auto& x){w.s(x.first);w.expr(x.second);});
    w.vec(d.records,[&](auto& r){w.s(r.name);w.u(r.size);w.vec(r.fields,[&](auto& f){w.s(f.name);w.u(f.width);w.u(f.offset);});});
    w.vec(d.tables,[&](auto& t){w.s(t.name);w.s(t.record);w.s(t.parent);w.expr(t.offset);w.expr(t.count);w.expr(t.stride);w.expr(t.when);w.u(t.until);w.u(unsigned(t.role));w.expressions(t.checks);w.vec(t.maps,[&](auto& m){w.s(m.key);w.u(m.string);w.expressions(m.args);});});
    w.vec(d.layouts,[&](auto& x){w.s(x.name);w.vec(x.steps,[&](auto& s){w.u(unsigned(s.kind));w.s(s.name);w.expr(s.a);w.expr(s.b);w.expr(s.c);w.u(s.width);});});
    w.vec(d.relocations,[&](auto& r){w.s(r.name);w.u(r.machine);w.u(r.id);w.u(r.width);w.u(r.sign);w.u(r.s+1);w.u(r.a+1);w.u(r.p+1);if(extended){w.u(unsigned(r.field));w.u(r.bias);w.u(r.instruction);}});
    require(w.out.size()<=l.descriptor,"BFOIR size limit");return std::move(w.out);
}
inline Descriptor decode_bfoir(View v,Limits l={}){
    constexpr std::array<std::uint8_t,8> magic{'B','F','O','I','R',1,'\r','\n'};
    require(v.size()>=magic.size()&&v.size()<=l.descriptor&&std::equal(magic.begin(),magic.begin()+5,v.begin())&&(v[5]==1||v[5]==2)&&v[6]==magic[6]&&v[7]==magic[7],"invalid BFOIR framing");
    detail::Decoder r{v,8,l.descriptor};Descriptor d;
    d.name=r.s();d.endian=r.small(1)?Endian::big:Endian::little;d.bits=r.small(64);d.fallback=r.small(1)!=0;
    d.probes=r.expressions();d.checks=r.expressions();
    d.variables=r.vec<std::pair<std::string,Expr>>([&]{auto key=r.s();auto expr=r.expr();return std::make_pair(std::move(key),std::move(expr));});
    d.records=r.vec<Record>([&]{Record x;x.name=r.s();x.size=r.u();x.fields=r.vec<Field>([&]{Field f;f.name=r.s();f.width=r.small(8);f.offset=r.u();return f;});return x;});
    d.tables=r.vec<Table>([&]{Table t;t.name=r.s();t.record=r.s();t.parent=r.s();t.offset=r.expr();t.count=r.expr();t.stride=r.expr();t.when=r.expr();t.until=r.small(1)!=0;t.role=Role(r.small(unsigned(Role::member)));t.checks=r.expressions();t.maps=r.vec<Mapping>([&]{Mapping m;m.key=r.s();m.string=r.small(3);m.args=r.expressions();return m;});return t;});
    d.layouts=r.vec<LayoutRecipe>([&]{LayoutRecipe x;x.name=r.s();x.steps=r.vec<LayoutStep>([&]{LayoutStep s;s.kind=LayoutStep::Kind(r.small(2));s.name=r.s();s.a=r.expr();s.b=r.expr();s.c=r.expr();s.width=r.small(8);return s;});return x;});
    d.relocations=r.vec<Reloc>([&]{Reloc x;x.name=r.s();x.machine=r.u();x.id=r.u();x.width=r.small(8);x.sign=r.small(1)!=0;x.s=int(r.small(2))-1;x.a=int(r.small(2))-1;x.p=int(r.small(2))-1;if(v[5]==2){x.field=RelocField(r.small(std::size(reloc_field_names)-1));x.bias=r.small(16);x.instruction=r.small(1)!=0;}return x;});
    require(r.pos==v.size(),"trailing BFOIR data");validate(d);return d;
}
inline Descriptor load_descriptor(const std::filesystem::path& path,Limits l={}){
    auto b=load_file(path,l.descriptor);
    return path.extension()==".bfoir"?decode_bfoir(b,l):compile(as_text(b),l);
}
inline std::string cpp_string(std::string_view value){
    std::ostringstream o;o<<'"';
    for(unsigned char c:value){ // octal escapes have a fixed width, unlike hexadecimal escapes
        if(c>=32&&c<=126&&c!='"'&&c!='\\')o<<char(c);
        else o<<'\\'<<char('0'+(c>>6))<<char('0'+((c>>3)&7))<<char('0'+(c&7));
    }o<<'"';return o.str();
}
inline std::string cpp_expr(const Expr& expr){
    std::string s="archbfo::Expr{"+cpp_string(expr.op)+","+std::to_string(expr.literal)+"ULL,{";
    for(auto& x:expr.args)s+=cpp_expr(x)+",";
    return s+"}}";
}
inline std::string generate_header(const Descriptor& d,std::string_view name="descriptor"){
    validate(d);
    require(!name.empty()&&(std::isalpha(static_cast<unsigned char>(name[0]))||name[0]=='_'),"invalid native identifier");
    for(unsigned char c:name)require(std::isalnum(c)||c=='_',"invalid native identifier");
    std::ostringstream o;o<<"#pragma once\n#include <archbfo/descriptor.hpp>\nnamespace archbfo_generated {\ninline archbfo::Descriptor "<<name<<"() {\n  using namespace archbfo;\n  Descriptor d;\n";
    auto q=[](std::string_view s){return cpp_string(s);};
    auto x=[](const Expr& e){return cpp_expr(e);};
    o<<"d.name="<<q(d.name)<<";d.endian=Endian::"<<(d.endian==Endian::little?"little":"big")<<";d.bits="<<d.bits<<";d.fallback="<<d.fallback<<";\n";
    for(auto& p:d.probes)o<<"d.probes.push_back("<<x(p)<<");\n";
    for(auto& p:d.checks)o<<"d.checks.push_back("<<x(p)<<");\n";
    for(auto& [k,e]:d.variables)o<<"d.variables.emplace_back("<<q(k)<<","<<x(e)<<");\n";
    for(auto& r:d.records){
        o<<"d.records.push_back(Record{"<<q(r.name)<<","<<r.size<<"ULL,{";
        for(auto& f:r.fields)o<<"Field{"<<q(f.name)<<","<<f.width<<","<<f.offset<<"ULL},";
        o<<"}});\n";
    }
    for(auto& t:d.tables){
        o<<"{Table t;t.name="<<q(t.name)<<";t.record="<<q(t.record)<<";t.parent="<<q(t.parent)<<";t.offset="<<x(t.offset)<<";t.count="<<x(t.count)<<";t.stride="<<x(t.stride)<<";t.when="<<x(t.when)<<";t.until="<<t.until<<";t.role=Role("<<unsigned(t.role)<<");\n";
        for(auto& e:t.checks)o<<"t.checks.push_back("<<x(e)<<");\n";
        for(auto& m:t.maps){o<<"t.maps.push_back(Mapping{"<<q(m.key)<<","<<m.string<<",{";for(auto& e:m.args)o<<x(e)<<",";o<<"}});\n";}
        o<<"d.tables.push_back(std::move(t));}\n";
    }
    for(auto& r:d.relocations)o<<"d.relocations.push_back(Reloc{"<<r.machine<<"ULL,"<<r.id<<"ULL,"<<q(r.name)<<","<<r.width<<","<<r.sign<<","<<r.s<<","<<r.a<<","<<r.p<<",RelocField("<<unsigned(r.field)<<"),"<<r.bias<<","<<r.instruction<<"});\n";
    for(auto& l:d.layouts){o<<"{LayoutRecipe r;r.name="<<q(l.name)<<";\n";for(auto& s:l.steps)o<<"r.steps.push_back(LayoutStep{LayoutStep::Kind("<<unsigned(s.kind)<<"),"<<q(s.name)<<","<<x(s.a)<<","<<x(s.b)<<","<<x(s.c)<<","<<s.width<<"});\n";o<<"d.layouts.push_back(std::move(r));}\n";}
    o<<"validate(d);return d;\n}\n}\n";return o.str();
}
}
