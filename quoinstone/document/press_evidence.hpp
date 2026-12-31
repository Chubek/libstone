#pragma once
#include "press_layout.hpp"
#ifndef QUOINSTONE_PRESS_CERTIFICATES
#error "Press evidence verification requires QUOINSTONE_PRESS_CERTIFICATES"
#endif
#include <charconv>
namespace quoinstone::document::press_layout {
inline constexpr std::size_t evidence_limit=32*1024*1024;
inline constexpr std::size_t evidence_record_limit=16384;

// Standalone verifier for the exact aggregate models carried in a QPF1 stream.
// The witness is reconstructed, not accepted from the evidence. No external
// document, node list, or renderer is authenticated by this stream.
inline std::size_t verify_evidence(std::string_view stream,press::Limits limits={}){
    press::bounded(stream.size()<=evidence_limit,"packing evidence stream limit");
    std::size_t records=0;
    auto field=[&](std::size_t max){
        auto end=stream.find('\n');
        press::require(end!=stream.npos&&end!=0&&end<=max,"invalid QPF1 field");
        auto text=stream.substr(0,end);stream.remove_prefix(end+1);return text;
    };
    auto quantity=[&]{
        auto text=field(16);
        auto q=press::Q::parse(text);
        // QPF1's current writer produces integral micro-big-points.
        press::require(q.str()==text&&q.denominator()==press::Integer(1)&&
                       press::abs(q)<=press::Q(100000000000000LL),"invalid QPF1 quantity");
        return q;
    };
    while(!stream.empty()){
        press::bounded(++records<=evidence_record_limit,"packing evidence record limit");
        press::require(stream.starts_with("QPF1\n"),"wrong QPF1 record header");
        stream.remove_prefix(5);
        press::Glue g;g.natural=quantity();auto target=quantity();
        for(auto& q:g.stretch){q=quantity();press::require(q>=press::Q(0),"negative stretch");}
        for(auto& q:g.shrink){q=quantity();press::require(q>=press::Q(0),"negative shrink");}
        auto length=field(20);std::size_t size=0;auto result=std::from_chars(length.data(),length.data()+length.size(),size);
        press::require(result.ec==std::errc{}&&result.ptr==length.data()+length.size()&&
                       std::to_string(size)==length&&size<=stream.size()&&size>0,"invalid QPF1 proof length");
        press::bounded(size<=limits.bytes,"packing evidence proof byte limit");
        auto proof=press::proof::decode_fit(stream.substr(0,size),limits);stream.remove_prefix(size);
        std::vector<press::Atom> atoms{g};press::PackPolicy policy;policy.limit_stretch=false;
        auto fit=press::fit(atoms,press::Axis::Inline,target,policy,limits);
        press::require(bool(fit)&&press::proof::replay(atoms,press::Axis::Inline,*fit,proof,policy,limits),
                       "packing certificate replay failed");
    }
    press::require(records>0,"packing evidence stream is empty");
    return records;
}
}
