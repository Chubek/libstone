#pragma once
#include "Proof.hpp"
#include <charconv>
namespace press::proof {
namespace wire {
inline void append(std::string& out,std::string_view s,Limits l){
    bounded(out.size()<=l.bytes&&s.size()<=l.bytes-out.size(),"evidence wire byte limit");
    out.append(s);
}
inline void field(std::string& out,std::string_view s,Limits l){
    append(out,std::to_string(s.size()),l);append(out,"\n",l);append(out,s,l);
}
struct Reader{
    std::string_view data;
    Limits limits;
    std::size_t count(){
        auto end=data.find('\n');
        require(end!=data.npos&&end>0&&end<=20,"invalid evidence length");
        auto digits=data.substr(0,end);
        require(digits.size()==1||digits.front()!='0',"noncanonical evidence length");
        std::size_t n=0;auto r=std::from_chars(digits.data(),digits.data()+digits.size(),n);
        require(r.ec==std::errc{}&&r.ptr==digits.data()+digits.size(),"invalid evidence length");
        data.remove_prefix(end+1);return n;
    }
    std::string field(){
        auto n=count();bounded(n<=limits.bytes,"evidence field limit");require(n<=data.size(),"truncated evidence");
        std::string value(data.substr(0,n));data.remove_prefix(n);return value;
    }
    void magic(std::string_view m){require(data.substr(0,m.size())==m,"wrong evidence format");data.remove_prefix(m.size());}
};
}
inline std::string encode(const FitEvidence& e,Limits l={}){
    bounded(e.fsp.size()<=l.work,"certificate count limit");
    std::string data;wire::append(data,"PAF1\n",l);
    wire::append(data,std::to_string(e.fsp.size())+"\n",l);
    for(auto& text:e.fsp)wire::field(data,text,l);
    return data;
}
inline FitEvidence decode_fit(std::string_view text,Limits l={}){
    bounded(text.size()<=l.bytes,"evidence wire limit");wire::Reader r{text,l};r.magic("PAF1\n");
    auto n=r.count();bounded(n<=l.work&&n<=r.data.size()/2,"certificate count limit");
    FitEvidence e;for(std::size_t i=0;i<n;++i)e.fsp.push_back(r.field());
    require(r.data.empty(),"trailing evidence bytes");return e;
}
inline std::string encode(const LayoutEvidence& e,Limits l={}){
    bounded(e.fragments.size()<=l.items,"fragment count limit");
    std::string data;wire::append(data,"PAL1\n",l);wire::append(data,std::to_string(e.fragments.size())+"\n",l);
    for(auto& f:e.fragments)wire::field(data,encode(f,l),l);
    return data;
}
inline LayoutEvidence decode_layout(std::string_view text,Limits l={}){
    bounded(text.size()<=l.bytes,"evidence wire limit");wire::Reader r{text,l};r.magic("PAL1\n");
    auto n=r.count();bounded(n<=l.items&&n<=r.data.size()/2,"fragment count limit");
    LayoutEvidence e;for(std::size_t i=0;i<n;++i)e.fragments.push_back(decode_fit(r.field(),l));
    require(r.data.empty(),"trailing evidence bytes");return e;
}
}
