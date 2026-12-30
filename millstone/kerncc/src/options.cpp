#include <kerncc/kerncc.hpp>
#include <fstream>
#include <algorithm>
namespace millstone::kerncc {
Parameters Parameters::one_and_done() {
    Parameters p; p.limits.bytes=32u*1024u*1024u; p.limits.nodes=150000;
    p.limits.edges=600000; p.limits.depth=256; return p;
}
Parameters Parameters::ever_lasting() {
    Parameters p; p.preset=Preset::EverLasting; p.collect_analysis=true;
    p.retain_filter_history=true; p.native_optimization=2; return p;
}
void Compiler::add_filter(Filter f) {
    if(f.name.empty()||!f.apply)throw Error("filter requires a name and callback");
    if(std::any_of(filters_.begin(),filters_.end(),[&](const Filter& x){return x.name==f.name;}))
        throw Error("duplicate filter: "+f.name);
    filters_.push_back(std::move(f));
}
Filtered apply_filters(Input in, const Parameters& p, const std::vector<Filter>& fs) {
    if(in.name.empty()||in.filename.empty()||in.bytes.size()>p.limits.bytes||in.bytes.find('\0')!=std::string::npos)
        throw Error("invalid or oversized kernel source");
    Filtered r{std::move(in),Json::array()};
    for(const auto& f:fs) {
        if(!f.apply||f.name.empty())throw Error("invalid filter");
        auto before=p.retain_filter_history?am8::kernir::sha256(r.input.bytes):std::string{};
        auto next=f.apply(r.input);
        if(next.size()>p.limits.bytes||next.find('\0')!=std::string::npos)
            throw Error("filter returned invalid or oversized source: "+f.name);
        if(p.retain_filter_history)
            r.history.push_back({{"name",f.name},{"before",before},{"after",am8::kernir::sha256(next)}});
        else r.history.push_back({{"name",f.name}});
        r.input.bytes=std::move(next);
    }
    return r;
}
std::string read_file(const std::filesystem::path& path,std::size_t limit) {
    std::ifstream in(path,std::ios::binary);
    if(!in)throw Error("cannot read "+path.string());
    std::string s; char b[8192];
    while(in) {
        in.read(b,sizeof b); auto n=std::size_t(in.gcount());
        if(n>limit-s.size())throw Error("input file exceeds budget");
        s.append(b,n);
    }
    if(!in.eof())throw Error("read failed");
    return s;
}
} // namespace millstone::kerncc

#include <cstdio>
#include <unistd.h>
namespace millstone::kerncc {
void write_file(const std::filesystem::path& path,std::string_view bytes) {
    auto absolute=std::filesystem::absolute(path);
    auto pattern=(absolute.parent_path()/".kerncc-XXXXXX").string();
    std::vector<char> temp(pattern.begin(),pattern.end());temp.push_back(0);
    int fd=mkstemp(temp.data());if(fd<0)throw Error("cannot create temporary output");
    FILE* file=fdopen(fd,"wb");
    if(!file){close(fd);unlink(temp.data());throw Error("cannot open temporary output");}
    bool ok=fwrite(bytes.data(),1,bytes.size(),file)==bytes.size();
    if(fclose(file)!=0)ok=false;
    if(!ok||std::rename(temp.data(),absolute.string().c_str())!=0) {
        unlink(temp.data());throw Error("failed to publish output");
    }
}
}
