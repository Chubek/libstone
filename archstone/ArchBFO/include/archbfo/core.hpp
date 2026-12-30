#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#if defined(__unix__) || defined(__APPLE__)
#include <cerrno>
#include <cstdlib>
#include <unistd.h>
#endif

namespace archbfo {
using U = std::uint64_t;
using I = std::int64_t;
using Bytes = std::vector<std::uint8_t>;
using View = std::span<const std::uint8_t>;
enum class Endian { little, big };
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
inline void require(bool condition, std::string_view message) {
    if (!condition) throw Error(std::string(message));
}
struct Limits {
    U file = 512ull << 20, rows = 1000000, descriptor = 4ull << 20,
      operations = 64000000, strings = 64ull << 20;
};
inline U add(U a,U b) { require(b <= UINT64_MAX-a,"addition overflow"); return a+b; }
inline U mul(U a,U b) { require(!a || b <= UINT64_MAX/a,"multiplication overflow"); return a*b; }
inline U sub(U a,U b) { require(a>=b,"subtraction underflow"); return a-b; }
inline U div(U a,U b) { require(b!=0,"division by zero"); return a/b; }
inline U align(U a,U b) { require(b && !(b&(b-1)),"invalid alignment"); U remainder=a&(b-1);return remainder?add(a,b-remainder):a; }
inline View slice(View v,U off,U size) {
    require(off<=v.size() && size<=v.size()-off,"range outside file");
    return v.subspan(static_cast<std::size_t>(off),static_cast<std::size_t>(size));
}
inline U read(View v,U off,unsigned n,Endian e) {
    require(n==1||n==2||n==4||n==8,"invalid integer width");
    auto s=slice(v,off,n); U result=0;
    for(unsigned i=0;i<n;++i) result=(result<<8)|s[e==Endian::big?i:n-1-i];
    return result;
}
inline void put(Bytes& v,U off,unsigned n,U value,Endian e) {
    require(n==1||n==2||n==4||n==8,"invalid integer width");
    (void)slice(v,off,n);
    require(n==8 || value < (U(1)<<(8*n)),"field overflow");
    for(unsigned i=0;i<n;++i) v[off+(e==Endian::little?i:n-1-i)]=std::uint8_t(value>>(8*i));
}
inline I signed_value(U v,unsigned bits) {
    require(bits && bits<=64,"invalid sign width");
    if(bits<64) { U mask=(U(1)<<bits)-1; v&=mask; if(v&(U(1)<<(bits-1))) v|=~mask; }
    return std::bit_cast<I>(v);
}
inline Bytes load_file(const std::filesystem::path& path,U max=Limits{}.file) {
    std::ifstream f(path,std::ios::binary|std::ios::ate); require(bool(f),"cannot open file");
    auto size=f.tellg(); require(size>=0 && U(size)<=max,"file size limit");
    Bytes out(static_cast<std::size_t>(size));
    f.seekg(0); if(!out.empty()) f.read(reinterpret_cast<char*>(out.data()),size);
    require(bool(f),"short read"); return out;
}
inline std::string as_text(View v) { return v.empty()?std::string{}:std::string(reinterpret_cast<const char*>(v.data()),v.size()); }
inline void save_file(const std::filesystem::path& path,View v) {
#if defined(__unix__) || defined(__APPLE__)
    std::string pattern=path.string()+".tmp.XXXXXX";
    std::vector<char> temp(pattern.begin(),pattern.end());temp.push_back(0);
    int fd=::mkstemp(temp.data());require(fd>=0,"cannot create exclusive temporary output");
    try {
        std::size_t written=0;
        while(written<v.size()){
            auto n=::write(fd,v.data()+written,std::min<std::size_t>(v.size()-written,1u<<20));
            if(n<0&&errno==EINTR)continue;
            require(n>0,"output write failed");written+=static_cast<std::size_t>(n);
        }
        int status=::close(fd);fd=-1;require(status==0,"output close failed");
        std::filesystem::rename(temp.data(),path);
    }catch(...){if(fd>=0)::close(fd);::unlink(temp.data());throw;}
#else
    (void)path;(void)v;throw Error("atomic publication unavailable on this host");
#endif
}
inline bool power2_or_zero(U v) { return !v || !(v&(v-1)); }
struct Range { U offset=0,size=0; };
enum class Role { none, section, symbol, relocation, segment, member };
struct Field { std::string name; unsigned width=0; U offset=0; };
struct Record { std::string name; U size=0; std::vector<Field> fields; };
struct Row {
    U offset=0, index=0, parent=UINT64_MAX;
    std::map<std::string,U,std::less<>> values;
    U get(std::string_view key) const {
        auto i=values.find(key); require(i!=values.end(),"unknown row field: "+std::string(key));return i->second;
    }
};
inline Row read_record(View v,const Record& r,U off,Endian e) {
    (void)slice(v,off,r.size);Row out;out.offset=off;
    for(auto& f:r.fields) out.values.emplace(f.name,read(v,add(off,f.offset),f.width,e));
    return out;
}
}
