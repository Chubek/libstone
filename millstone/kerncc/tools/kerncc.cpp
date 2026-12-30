#include <kerncc/kerncc.hpp>
#include <kerncc/catalog.hpp>
#include <cerrno>
#include <cstdio>
#include <iostream>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
using namespace millstone::kerncc;

// Cache only translation units for which preprocessing cannot open another
// file or expand a volatile builtin. This intentionally rejects many valid C
// files; unsupported inputs retain the ordinary compilation path.
static bool cacheable(std::string_view s) {
    return s.find_first_of("#?\\%") == s.npos && s.find("__") == s.npos;
}

// Bind entries to the actual executable and all file-backed loaded objects.
// Fail closed if a mapped object was replaced/unlinked or cannot be read.
static std::optional<Json> tool_identity() {
    std::ifstream maps("/proc/self/maps");
    if(!maps)return {};
    Json files=Json::object(); std::string line;
    while(std::getline(maps,line)) {
        unsigned long long inode=0; unsigned maj=0,min=0; int pos=0;
        if(std::sscanf(line.c_str(),"%*s %*s %*s %x:%x %llu %n",&maj,&min,&inode,&pos)!=3)
            return {};
        if(!inode)continue;
        auto path=line.substr(pos);
        if(path.empty()||path[0]!='/'||path.ends_with(" (deleted)"))return {};
        if(files.contains(path))continue;
        struct stat st{};
        if(stat(path.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_ino!=inode)return {};
        try { files[path]=am8::kernir::sha256(read_file(path,512u*1024u*1024u)); }
        catch(...) { return {}; }
    }
    if(!maps.eof()||files.empty())return {};
    return files;
}

static bool private_cache(const std::string& path) {
    if(mkdir(path.c_str(),0700)&&errno!=EEXIST)return false;
    struct stat st{};
    return !lstat(path.c_str(),&st)&&S_ISDIR(st.st_mode)&&st.st_uid==geteuid()&&
           !(st.st_mode&0077);
}

int main(int argc,char** argv) {
    try {
        if(argc==1||std::string_view(argv[1])=="--help") {
            std::cout<<"kerncc [--preset One-and-Done|Ever-Lasting] [-I DIR] [-D MACRO] [--export NAME]\n"
                 "       [--analysis|--no-analysis] [--system-includes] [--binary] [--filter-prefix FILE]\n"
                 "       [--catalog MILLSTONE] [--cache-dir PRIVATE_DIR] INPUT -o OUTPUT.krnir\n";
            return argc==1?2:0;
        }
        // Select the preset first, then apply custom overrides in argument order.
        Parameters p=Parameters::one_and_done();
        for(int i=1;i<argc;i++)if(std::string_view(argv[i])=="--preset") {
            if(++i==argc)throw Error("missing preset");
            std::string_view s=argv[i];
            if(s=="Ever-Lasting")p=Parameters::ever_lasting();
            else if(s=="One-and-Done")p=Parameters::one_and_done();
            else throw Error("unknown preset");
        }
        bool binary=false; std::string input,output,catalog,cache_dir;std::vector<Filter> filters;
        for(int i=1;i<argc;i++) {
            std::string s=argv[i]; auto arg=[&]{if(++i==argc)throw Error("missing argument to "+s);return std::string(argv[i]);};
            if(s=="--preset"){(void)arg();}
            else if(s=="-I")p.includes.push_back(arg());
            else if(s.starts_with("-I")&&s.size()>2)p.includes.push_back(s.substr(2));
            else if(s=="-D")p.defines.push_back(arg());
            else if(s.starts_with("-D")&&s.size()>2)p.defines.push_back(s.substr(2));
            else if(s=="--export")p.exports.push_back(arg());
            else if(s=="--analysis")p.collect_analysis=true;
            else if(s=="--no-analysis")p.collect_analysis=false;
            else if(s=="--system-includes")p.allow_system_includes=true;
            else if(s=="--binary")binary=true;
            else if(s=="--catalog")catalog=arg();
            else if(s=="--cache-dir")cache_dir=arg();
            else if(s=="--filter-prefix"){
                auto file=arg();auto prefix=read_file(file,p.limits.bytes);
                filters.push_back({"prefix:"+file,[prefix=std::move(prefix)](const Input& in){return prefix+"\n"+in.bytes;}});
            } else if(s=="-o")output=arg();
            else if(s.starts_with("-"))throw Error("unknown option: "+s);
            else {if(!input.empty())throw Error("multiple inputs");input=s;}
        }
        if(input.empty()||output.empty())throw Error("input and -o output required");
        std::optional<Input> snapshot;
        std::string cache_path;
        if(!cache_dir.empty()&&catalog.empty()&&filters.empty()&&p.includes.empty()&&
           p.defines.empty()&&!p.allow_system_includes) {
            auto path=std::filesystem::absolute(input).lexically_normal();
            snapshot=Input{std::filesystem::path(input).stem().string(),path.string(),
                           read_file(path,p.limits.bytes)};
            if(cacheable(snapshot->bytes)&&private_cache(cache_dir)) {
                if(auto identity=tool_identity()) {
                    Json key={{"format","kerncc-cli-cache-1"},{"tools",*identity},
                              {"cwd",std::filesystem::current_path().string()},
                              {"filename",snapshot->filename},{"name",snapshot->name},
                              {"source",am8::kernir::sha256(snapshot->bytes)},
                              {"preset",int(p.preset)},{"analysis",p.collect_analysis},
                              {"exports",p.exports},{"binary",binary}};
                    cache_path=(std::filesystem::path(cache_dir)/am8::kernir::sha256(key.dump())).string();
                    try {
                        auto entry=read_file(cache_path,p.limits.bytes+128);
                        if(entry.size()>=64&&entry.substr(0,64)==am8::kernir::sha256(std::string_view(entry).substr(64))) {
                            write_file(output,std::string_view(entry).substr(64));
                            return 0;
                        }
                    } catch(const std::exception&) { /* miss or corrupt entry */ }
                }
            }
        }
        Module m;
        if(!catalog.empty())m=Catalog::read(catalog).compile(input,p,filters);
        else {Compiler c(p);for(auto& f:filters)c.add_filter(f);m=snapshot?c.compile(std::move(*snapshot)):c.compile_file(input);}
        auto bytes=binary?am8::kernir::encode_binary(m,p.limits):am8::kernir::encode(m,p.limits);
        if(!cache_path.empty()) {
            try { write_file(cache_path,am8::kernir::sha256(bytes)+bytes); }
            catch(const std::exception&) { /* cache failure is not a compile failure */ }
        }
        write_file(output,bytes); return 0;
    } catch(const std::exception& e){std::cerr<<"kerncc: "<<e.what()<<"\n";return 1;}
}
