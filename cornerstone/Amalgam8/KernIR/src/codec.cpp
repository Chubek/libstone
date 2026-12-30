#include <kernir/model.hpp>
#include <mulib-sha.h>
#include <array>
namespace am8::kernir {
std::string sha256(std::string_view s) {
    std::array<unsigned char,32> h{};
    if(!mulib_sha256(s.data(),s.size(),h.data()))throw Error("SHA-256 failure");
    const char* hex="0123456789abcdef"; std::string r; r.reserve(64);
    for(auto b:h){r+=hex[b>>4];r+=hex[b&15];} return r;
}
std::string encode(const Module& m, Limits l) {
    verify(m,l);
    try {
        auto s=Json(m).dump();
        if(s.size()>l.bytes)throw Error("KernIR serialization budget exceeded");
        return s;
    } catch(const Json::exception& e){throw Error(std::string("cannot encode KernIR JSON: ")+e.what());}
}
Module decode(std::string_view s, Limits l) {
    if(s.size()>l.bytes)throw Error("KernIR input budget exceeded");
    try {
        auto cb=[&](int depth,Json::parse_event_t,Json&) {
            if(depth>32)throw Error("KernIR JSON nesting exceeded");
            return true;
        };
        auto j=Json::parse(s.begin(),s.end(),cb);
        if(!j.is_object()||!j.at("nodes").is_array()||j.at("nodes").size()>l.nodes)
            throw Error("KernIR node budget exceeded");
        std::size_t edges=0;
        for(const auto& node:j.at("nodes")) {
            const auto& children=node.at("children");
            if(!children.is_array()) throw Error("KernIR children must be an array");
            if(children.size()>l.edges-edges) throw Error("KernIR edge budget exceeded");
            edges+=children.size();
        }
        auto m=j.get<Module>(); verify(m,l); return m;
    } catch(const Json::exception& e){throw Error(std::string("invalid KernIR JSON: ")+e.what());}
}
std::string encode_binary(const Module& m, Limits l) {
    auto s=encode(m,l); std::string b="KRNIR\x01\r\n";
    for(unsigned i=0;i<8;i++)b+=char((std::uint64_t(s.size())>>(i*8))&255);
    b+=sha256(s); b+=s; return b;
}
Module decode_binary(std::string_view b, Limits l) {
    if(b.size()<80||b.substr(0,8)!="KRNIR\x01\r\n")throw Error("invalid KernIR binary header");
    std::uint64_t n=0; for(unsigned i=0;i<8;i++)n|=std::uint64_t(static_cast<unsigned char>(b[8+i]))<<(i*8);
    if(n>l.bytes||n!=b.size()-80||sha256(b.substr(80))!=b.substr(16,64))
        throw Error("invalid KernIR binary length/digest");
    return decode(b.substr(80),l);
}
} // namespace am8::kernir
