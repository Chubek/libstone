#pragma once
#include "Verified.hpp"

namespace Henpeck::proofgen {
namespace verified_wire {
class Writer {
    std::string bytes_="HPV1;";
    std::size_t cap_;
public:
    explicit Writer(std::size_t cap):cap_(cap){bounded(bytes_.size()<=cap_,"certificate byte limit");}
    void field(std::string_view value){
        auto prefix=std::to_string(value.size())+":";
        bounded(prefix.size()<=cap_-bytes_.size()&&value.size()<=cap_-bytes_.size()-prefix.size(),"certificate byte limit");
        bytes_+=prefix;bytes_.append(value.data(),value.size());
    }
    void count(std::size_t n){field(std::to_string(n));}
    std::string take(){return std::move(bytes_);}
};
class Reader{
    std::string_view s_;std::size_t pos_=5;
    static std::size_t decimal(std::string_view v){
        require(!v.empty()&&(v.size()==1||v.front()!='0'),"noncanonical certificate count");
        std::size_t x=0;
        for(auto c:v){
            require(c>='0'&&c<='9',"invalid certificate count");
            auto digit=static_cast<std::size_t>(c-'0');
            require(x<=(std::numeric_limits<std::size_t>::max()-digit)/10,"certificate count overflow");
            x=x*10+digit;
        }return x;
    }
public:
    Reader(std::string_view s,std::size_t cap):s_(s){
        bounded(s.size()<=cap,"certificate byte limit");
        require(s.substr(0,5)=="HPV1;","certificate version mismatch");
    }
    std::string_view field(){
        auto end=s_.find(':',pos_);require(end!=std::string_view::npos,"missing certificate field");
        auto n=decimal(s_.substr(pos_,end-pos_));pos_=end+1;
        require(n<=s_.size()-pos_,"truncated certificate field");
        auto v=s_.substr(pos_,n);pos_+=n;return v;
    }
    std::size_t count(std::size_t cap){
        auto n=decimal(field());bounded(n<=cap,"certificate count limit");return n;
    }
    void finish(){require(pos_==s_.size(),"trailing certificate data");}
};
}
inline std::string serialize_verified(const VerifiedArtifact& a,const VerifiedLimits& l={}){
    verified_detail::limits_for(a,l);
    verified_wire::Writer w(l.ir.bytes);
    w.field(serialize(a.input,l.ir));w.field(serialize(a.output,l.ir));
    w.count(a.passes.size());
    for(const auto& p:a.passes){
        require(verified_detail::valid_pass(p.kind),"invalid certificate pass");
        w.count(static_cast<std::size_t>(p.kind));w.count(p.parent);w.count(p.begin);w.count(p.end);
    }
    w.count(a.steps.size());
    for(const auto& s:a.steps){
        require(s.rule>=RewriteRule::Constant&&s.rule<=RewriteRule::Inline,"invalid certificate rule");
        w.count(s.function);w.count(static_cast<std::size_t>(s.rule));
        bounded(s.path.size()<=l.ir.depth,"path depth limit");w.count(s.path.size());
        for(auto i:s.path)w.count(i);
    }
    return w.take();
}
inline VerifiedArtifact deserialize_verified(std::string_view bytes,const VerifiedLimits& l={}){
    verified_wire::Reader r(bytes,l.ir.bytes);VerifiedArtifact a;
    a.input=Henpeck::proofgen::deserialize(r.field(),l.ir);a.output=Henpeck::proofgen::deserialize(r.field(),l.ir);
    auto n=r.count(l.max_passes);
    for(std::size_t i=0;i<n;++i){
        PassRecord p;p.kind=static_cast<PassKind>(r.count(static_cast<std::size_t>(PassKind::Inline)));
        p.parent=r.count(l.max_passes);p.begin=r.count(l.max_rewrites);p.end=r.count(l.max_rewrites);a.passes.push_back(p);
    }
    n=r.count(l.max_rewrites);
    for(std::size_t i=0;i<n;++i){
        RewriteStep s;s.function=r.count(l.ir.nodes);s.rule=static_cast<RewriteRule>(r.count(static_cast<std::size_t>(RewriteRule::Inline)));
        auto depth=r.count(l.ir.depth);for(std::size_t j=0;j<depth;++j)s.path.push_back(r.count(l.ir.nodes));
        a.steps.push_back(std::move(s));
    }
    r.finish();return a;
}
}
