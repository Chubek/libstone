#pragma once
#include "BranchIR.hpp"
#include <charconv>
#include <istream>
#include <iomanip>
#include <ostream>
#include <string_view>
namespace libstone::firestone::libbranch {
class ProfileReader {
    static Word number(std::istream& in) {
        std::string token;
        if(!(in>>std::setw(21)>>token)||token.size()>20) throw std::runtime_error("invalid profile number");
        Word v{};
        auto r=std::from_chars(token.data(),token.data()+token.size(),v);
        if(r.ec!=std::errc{}||r.ptr!=token.data()+token.size()) throw std::runtime_error("invalid profile number");
        return v;
    }
public:
    // Whitespace-delimited, versioned, decimal profile format.
    // to_chars makes serialization independent of caller stream formatting.
    static void put_number(std::ostream& out,Word n) {
        char buf[32];auto r=std::to_chars(buf,buf+sizeof(buf),n);
        if(r.ec!=std::errc{}) throw std::runtime_error("profile integer serialization failed");
        out.write(buf,r.ptr-buf);
    }
    static void write(std::ostream& out,const Profile& p) {
        out.write("LIBBRANCH 1 ",12);
        put_number(out,p.fingerprint);out.put(' ');put_number(out,p.counts.size());out.put('\n');
        for(const auto& [e,c]:p.counts) {
            put_number(out,e.source);out.put(' ');put_number(out,e.slot);out.put(' ');put_number(out,c);out.put('\n');
        }
        if(!out) throw std::runtime_error("profile write failed");
    }
    static Profile read(std::istream& in,std::size_t max_edges=1000000) {
        std::string magic;
        if(!(in>>std::setw(10)>>magic)||magic!="LIBBRANCH"||number(in)!=1) throw std::runtime_error("invalid profile header");
        Profile p{number(in),{}};
        auto n=number(in);
        if(n>max_edges) throw std::length_error("profile edge limit exceeded");
        for(Word i=0;i<n;++i) {
            auto id=number(in),slot=number(in),count=number(in);
            if(id>std::numeric_limits<BlockID>::max()||slot>1) throw std::runtime_error("invalid edge ID");
            if(!p.counts.emplace(EdgeID{static_cast<BlockID>(id),static_cast<unsigned>(slot)},count).second)
                throw std::runtime_error("duplicate profile edge");
        }
        in>>std::ws;
        if(in.bad()||!in.eof()) throw std::runtime_error("trailing profile data or read failure");
        return p;
    }
    static Profile read(std::istream& in,const CFG& cfg) {
        auto p=read(in,cfg.edges().size());p.validate(cfg);return p;
    }
    static Profile merge(const Profile& a,const Profile& b) {
        if(a.fingerprint!=b.fingerprint||a.counts.size()!=b.counts.size())
            throw std::invalid_argument("incompatible profiles");
        auto r=a;
        for(auto& [e,c]:r.counts) c=checked_add(c,b.counts.at(e));
        return r;
    }
};
} // namespace
