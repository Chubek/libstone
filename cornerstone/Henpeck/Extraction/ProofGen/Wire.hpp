#pragma once
#include "IR.hpp"
#include "IR.hpp"
#include <charconv>
namespace Henpeck::proofgen {
namespace wire_detail {
// Length-prefixed fields; no whitespace ambiguity, no unchecked
// arithmetic on untrusted sizes and no alternative encodings.
class Writer {
    std::string out_;
    Limits limits_;
public:
    explicit Writer(std::string prefix,Limits limits={}):out_(std::move(prefix)),limits_(limits){
        bounded(out_.size()<=limits_.bytes,"wire byte limit");
    }
    void field(std::string_view text){
        auto prefix=std::to_string(text.size())+":";
        bounded(prefix.size()<=limits_.bytes-out_.size()&&text.size()<=limits_.bytes-out_.size()-prefix.size(),"wire byte limit");
        out_+=prefix;out_.append(text);
    }
    void count(std::size_t n){field(std::to_string(n));}
    std::string take(){return std::move(out_);}
};
class Reader {
    std::string_view bytes_;
    std::size_t cursor_{};
    Budget budget_;
    std::size_t nodes_{};
    std::size_t decimal(std::string_view s){
        require(!s.empty()&&(s.size()==1||s.front()!='0'),"noncanonical count");
        std::size_t n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);
        require(r.ec==std::errc{}&&r.ptr==s.data()+s.size(),"malformed wire count");return n;
    }
public:
    Reader(std::string_view bytes,std::string_view prefix,Limits l={}):bytes_(bytes),budget_(l){
        bounded(bytes.size()<=l.bytes,"wire byte limit");
        require(bytes.substr(0,prefix.size())==prefix,"wrong wire kind");cursor_=prefix.size();
    }
    const Limits& limits()const noexcept{return budget_.limits();}
    void node(std::size_t depth){budget_.tick();budget_.depth(depth);bounded(depth<=512&&++nodes_<=limits().nodes,"wire structural limit");}
    std::string field(){
        budget_.tick();
        const auto prefix=bytes_.substr(cursor_,21);
        const auto colon=prefix.find(':');
        require(colon!=std::string_view::npos,"missing or oversized wire length");
        const auto n=decimal(prefix.substr(0,colon));cursor_+=colon+1;
        require(n<=bytes_.size()-cursor_,"truncated wire field");
        auto out=std::string(bytes_.substr(cursor_,n));cursor_+=n;return out;
    }
    std::size_t count(std::size_t cap){auto n=decimal(field());bounded(n<=cap,"wire count limit");return n;}
    void end(){require(cursor_==bytes_.size(),"trailing wire data");}
};
inline void type_write(Writer& w,const Type& t){w.count(static_cast<std::size_t>(t.kind));w.field(t.name);w.count(t.args.size());for(auto& x:t.args)type_write(w,x);}
inline Type type_read(Reader& r,std::size_t depth){r.node(depth);Type t;
    t.kind=static_cast<Ty>(r.count(static_cast<std::size_t>(Ty::Data)));t.name=r.field();
    auto n=r.count(r.limits().nodes);for(std::size_t i=0;i<n;++i)t.args.push_back(type_read(r,depth+1));return t;
}
inline void expr_write(Writer& w,const Expr& e){w.count(static_cast<std::size_t>(e.op));type_write(w,e.type);w.field(e.text);
    w.count(e.names.size());for(auto& n:e.names)w.field(n);
    w.count(e.kids.size());for(auto& c:e.kids)expr_write(w,c);
}
inline Expr expr_read(Reader& r,std::size_t depth){r.node(depth);Expr e;
    e.op=static_cast<Op>(r.count(static_cast<std::size_t>(Op::GroupFold)));e.type=type_read(r,depth+1);e.text=r.field();
    auto names=r.count(r.limits().nodes);for(std::size_t i=0;i<names;++i)e.names.push_back(r.field());
    auto kids=r.count(r.limits().nodes);for(std::size_t i=0;i<kids;++i)e.kids.push_back(expr_read(r,depth+1));return e;
}
}
inline std::string serialize(const Program& p,Limits l={}){
    verify(p,l);wire_detail::Writer w("HPIR1;",l);
    w.field(p.entry);w.count(p.data.size());
    for(auto& d:p.data){w.field(d.name);w.count(d.constructors.size());for(auto& c:d.constructors){w.field(c.name);w.count(c.fields.size());for(auto& t:c.fields)wire_detail::type_write(w,t);}}
    w.count(p.functions.size());
    for(auto& f:p.functions){w.field(f.name);w.count(f.params.size());for(auto& a:f.params){w.field(a.name);wire_detail::type_write(w,a.type);}wire_detail::type_write(w,f.result);wire_detail::expr_write(w,f.body);}
    return w.take();
}
inline Program deserialize(std::string_view text,Limits l={}){
    wire_detail::Reader r(text,"HPIR1;",l);Program p;p.entry=r.field();
    auto dn=r.count(l.nodes);for(std::size_t i=0;i<dn;++i){r.node(0);Datatype d;d.name=r.field();auto cn=r.count(l.nodes);
        for(std::size_t j=0;j<cn;++j){r.node(0);Constructor c;c.name=r.field();auto fn=r.count(l.nodes);for(std::size_t k=0;k<fn;++k)c.fields.push_back(wire_detail::type_read(r,0));d.constructors.push_back(std::move(c));}
        p.data.push_back(std::move(d));}
    auto n=r.count(l.nodes);for(std::size_t i=0;i<n;++i){r.node(0);Function f;f.name=r.field();auto an=r.count(l.nodes);for(std::size_t j=0;j<an;++j)f.params.push_back({r.field(),wire_detail::type_read(r,0)});f.result=wire_detail::type_read(r,0);f.body=wire_detail::expr_read(r,0);p.functions.push_back(std::move(f));}
    r.end();verify(p,l);require(serialize(p,l)==text,"noncanonical IR wire");return p;
}
}
