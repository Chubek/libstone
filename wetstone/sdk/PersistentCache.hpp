#pragma once
#include "../semantic-ir/TypedWire.hpp"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <atomic>
#include <functional>
#include <iomanip>
#include <system_error>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>
namespace wetstone::sdk {
struct CacheKey {
    std::string pass,version,settings;
    std::vector<std::string> dependencies;
    std::size_t budget=0;
    std::string canonical(const semantic::Function& f)const{
        if(pass.empty()||version.empty())throw std::invalid_argument("cache requires pass and version");
        std::ostringstream s;
        auto field=[&](std::string_view v){s<<v.size()<<':'<<v;};
        field(pass);field(version);field(settings);s<<budget<<';'<<dependencies.size()<<';';
        for(const auto& d:dependencies)field(d);
        field(semantic::typed_wire(f));return s.str();
    }
};
class PersistentCache {
    std::filesystem::path directory_;
    std::size_t max_bytes_;
    static std::string bucket(std::string_view data){
        std::uint64_t h=14695981039346656037ull;
        for(unsigned char c:data){h^=c;h*=1099511628211ull;}
        std::ostringstream s;s<<std::hex<<h;return s.str(); // exact key checked on every hit
    }
    std::filesystem::path path(std::string_view key)const{return directory_/(bucket(key)+".wcache");}
public:
    explicit PersistentCache(std::filesystem::path dir,std::size_t max_bytes=32*1024*1024):directory_(std::move(dir)),max_bytes_(max_bytes){
        std::filesystem::create_directories(directory_);
    }
    std::optional<std::string> lookup(std::string_view key)const{
        std::error_code ec;auto p=path(key);auto size=std::filesystem::file_size(p,ec);
        if(ec||size>max_bytes_||size<key.size())return {};
        std::ifstream in(p,std::ios::binary);std::string magic;std::size_t k,v;
        if(!(in>>magic>>k>>v)||magic!="WSC1"||in.get()!='\n'||k!=key.size()||k>max_bytes_||v>max_bytes_-k)return {};
        std::string stored(k,'\0');if(!in.read(stored.data(),static_cast<std::streamsize>(k))||stored!=key)return {};
        std::string value(v,'\0');if(!in.read(value.data(),static_cast<std::streamsize>(v))||in.peek()!=EOF)return {};
        return value;
    }
    // A caller may cache only complete, versioned products. Cache contents
    // are not proof certificates; untrusted cache storage requires replay.
    void put(std::string_view key,std::string_view value,bool complete){
        if(!complete||key.size()>max_bytes_||value.size()>max_bytes_-key.size())return;
        auto p=path(key);auto pattern=(directory_/".tmp-XXXXXX").string();
        std::vector<char> temp(pattern.begin(),pattern.end());temp.push_back('\0');
        int fd=mkstemp(temp.data());if(fd<0)throw std::runtime_error("cache temporary file");
        std::string data="WSC1 "+std::to_string(key.size())+" "+std::to_string(value.size())+"\n";
        if(data.size()>max_bytes_-key.size()-value.size()){::close(fd);std::filesystem::remove(temp.data());return;}
        data+=key;data+=value;
        std::size_t offset=0;bool ok=true;
        while(offset<data.size()){
            auto n=::write(fd,data.data()+offset,data.size()-offset);
            if(n<0&&errno==EINTR)continue;
            if(n<=0){ok=false;break;}offset+=static_cast<std::size_t>(n);
        }
        if(ok&&::fsync(fd)<0)ok=false;
        if(::close(fd)<0)ok=false;
        if(ok){std::error_code ec;std::filesystem::rename(temp.data(),p,ec);ok=!ec;}
        if(!ok){std::filesystem::remove(temp.data());throw std::runtime_error("cache write failed");}
    }
    void invalidate(std::string_view key){if(lookup(key))std::filesystem::remove(path(key));}
    template<class Compute>
    std::pair<std::string,bool> get_or_compute(const CacheKey& key,const semantic::Function& f,Compute compute){
        auto canonical=key.canonical(f);
        if(auto cached=lookup(canonical))return {std::move(*cached),true};
        auto [value,complete]=compute();put(canonical,value,complete);return {std::move(value),false};
    }
};
}
