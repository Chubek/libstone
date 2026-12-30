#include <kernir/backend.hpp>
#include <dynidl/krnidl.hpp>
#include <fstream>
#include <sstream>
#include <system_error>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#if defined(__unix__) || defined(__APPLE__)
#include <sys/wait.h>
#include <unistd.h>
#endif
namespace am8::kernir {
namespace fs=std::filesystem;
namespace {
void write_checked(const fs::path& p,std::string_view s) {
    std::ofstream out(p,std::ios::binary|std::ios::trunc);
    if(!out)throw Error("cannot create "+p.string());
    out.write(s.data(),static_cast<std::streamsize>(s.size())); out.close();
    if(!out)throw Error("cannot write "+p.string());
}
std::string read_checked(const fs::path& p,std::size_t limit) {
    std::ifstream in(p,std::ios::binary); if(!in)throw Error("cannot open backend output");
    std::string out;char b[8192];
    while(in){in.read(b,sizeof b);auto n=std::size_t(in.gcount());
        if(n>limit-out.size())throw Error("backend output exceeded limit");
        out.append(b,n);}
    if(!in.eof())throw Error("backend output read failed");
    return out;
}
#if defined(__unix__) || defined(__APPLE__)
struct Temp {
    fs::path path;
    explicit Temp(const fs::path& parent) {
        auto s=(parent/".kerncc-XXXXXX").string();
        std::vector<char> chars(s.begin(),s.end());chars.push_back(0);
        auto p=::mkdtemp(chars.data());if(!p)throw Error("cannot make private output directory");path=p;
    }
    ~Temp(){std::error_code ec;fs::remove_all(path,ec);}
};
void run(const std::vector<std::string>& args) {
    if(args.empty()||args[0].empty())throw Error("missing backend executable");
    std::vector<char*> av;
    for(const auto& a:args){if(a.find('\0')!=a.npos)throw Error("NUL in backend argument");av.push_back(const_cast<char*>(a.c_str()));}
    av.push_back(nullptr);
    auto pid=fork();if(pid<0)throw Error("fork failed");
    if(pid==0){execvp(av[0],av.data());_exit(127);}
    int status=0;while(waitpid(pid,&status,0)<0){if(errno!=EINTR)throw Error("waitpid failed");}
    if(!WIFEXITED(status)||WEXITSTATUS(status))throw Error("backend executable failed: "+args[0]);
}
#endif
std::string wrappers(const Module& m) {
    std::string out;
    for(const auto& e:m.exports) {
        if(!e.definition)throw Error("native export lacks a definition: "+e.name);
        if(e.variadic)throw Error("native export lacks a fixed prototype: "+e.name);
        if(e.call_abi!="c-default")throw Error("unsupported native calling convention: "+e.name);
        // Verify the actual host compiler sees the same prototype.
        {
            out+="\n_Static_assert(_Generic(&"+e.name+", "+e.result+" (*)(";
            if(e.parameters.empty())out+="void";
            for(std::size_t i=0;i<e.parameters.size();i++){if(i)out+=", ";out+=e.parameters[i].declaration;}
            out+="): 1, default: 0), \"KrnIDL prototype mismatch\");\n";
        }
        if(!e.local)continue;
        out+="\n"+e.result+" "+e.symbol+"(";
        if(e.parameters.empty())out+="void";
        for(std::size_t i=0;i<e.parameters.size();i++) {
            if(e.parameters[i].name.empty())throw Error("static wrapper requires named arguments");
            if(i)out+=", ";
            out+=e.parameters[i].declaration;
        }
        out+=") { ";
        if(e.result!="void")out+="return ";
        out+=e.name+"(";
        for(std::size_t i=0;i<e.parameters.size();i++){if(i)out+=", ";out+=e.parameters[i].name;}
        out+="); }\n";
    }
    return out;
}
std::string abi_checks(const Module& m) {
    std::string s="\n#include <limits.h>\n";
    s+="_Static_assert(CHAR_BIT == "+std::to_string(m.target.at("char_bits").get<unsigned>())+
       ", \"KernIR target char width mismatch\");\n";
    auto add=[&](const char* type,const char* key) {
        auto bits=m.target.at(key).get<unsigned>();
        s+="_Static_assert(sizeof("+std::string(type)+") * "+std::to_string(m.target.at("char_bits").get<unsigned>())+
           " == "+std::to_string(bits)+", \"KernIR target width mismatch\");\n";
    };
    add("short","short_bits");add("int","int_bits");add("long","long_bits");
    add("long long","long_long_bits");add("void *","pointer_bits");
    auto align=[&](const char* type,const char* key) {
        s+="_Static_assert(_Alignof("+std::string(type)+") == "+
           std::to_string(m.target.at(key).get<unsigned>())+
           ", \"KernIR target alignment mismatch\");\n";
    };
    align("int","int_alignment");align("void *","pointer_alignment");
    align("float","float_alignment");align("double","double_alignment");
    s+="_Static_assert(((char)-1 < 0) == "+std::to_string(m.target.at("char_signed").get<bool>())+
       ", \"KernIR target char signedness mismatch\");\n";
    return s;
}
// The replay file lives in a random private directory. Preserve the logical
// source name for __FILE__ and diagnostics instead of leaking that directory
// into the generated artifact. Escape bytes as a C string, not as directives.
std::string source_line(const std::string& filename) {
    std::string s="#line 1 \"";
    for(unsigned char c:filename) {
        if(c=='\\'||c=='"') { s+='\\';s+=char(c); }
        else if(c=='?'||c<32||c>=127) {
            s+='\\';s+=char('0'+((c>>6)&7));s+=char('0'+((c>>3)&7));s+=char('0'+(c&7));
        } else s+=char(c);
    }
    return s+"\"\n";
}
std::string section(std::string_view idl) {
    std::string blob("KRNIDL1\0",8);
    for(unsigned i=0;i<8;i++)blob+=char((std::uint64_t(idl.size())>>(i*8))&255);
    blob+=idl;
    std::string out="\n__attribute__((used,section(\".interface\"),aligned(1)))\n";
    out+="static const unsigned char krn_interface_v1_bytes[] = {";
    for(unsigned char c:blob)out+=std::to_string(c)+",";
    out+="};\n";return out;
}
} // namespace
void native_build(const Module& m,const fs::path& output,std::string_view kind,const BackendRequest& r) {
#if defined(__linux__)
    if(!r.trusted_native)throw Error("native backend requires explicit trusted input opt-in");
    if(kind!="object"&&kind!="archive"&&kind!="shared")throw Error("unsupported native artifact kind");
    if(r.optimization>3)throw Error("invalid optimization level");
    if(m.evidence.value("semantic_status",std::string{})!="checked")throw Error("native backend requires checked semantics");
    auto original=c_source(m,r).bytes;
    // System-header preprocessing is compiler-sensitive: Shiba may expose
    // different typedef guards than GCC. Replay the filtered source when
    // physical dependencies are present and check signatures in the backend.
    const bool replay=!m.dependencies.empty();
    if(replay) {
        if(m.evidence.value("filtered_sha256",std::string{})!=sha256(m.original))
            throw Error("filtered-source digest mismatch");
        if(m.evidence.contains("observed_dependency_sha256")) {
            for(auto& [path,digest]:m.evidence["observed_dependency_sha256"].items())
                if(sha256(read_checked(path,64u*1024u*1024u))!=digest.get<std::string>())
                    throw Error("observed dependency changed: "+path);
        }
        original=source_line(m.filename)+m.original;
    }
    auto parent=fs::absolute(output).parent_path(); Temp temp(parent);
    auto src=temp.path/"kernel.c",obj=temp.path/"kernel.o",result=temp.path/"result";
    original+=abi_checks(m); original+=wrappers(m);
    if(kind=="shared") {
        auto mdl=temp.path/"input.json",idl=temp.path/"interface.json";
        auto expected=Json::parse(interface_model(m).bytes);
        write_checked(mdl,expected.dump());
        run({r.neotmg,"pipe",mdl.string(),"--pass","krnidl","-o",idl.string()});
        auto payload=read_checked(idl,16u*1024u*1024u);
        tourchstone::dynidl::Interface generated(payload);
        auto j=generated.data();
        j.erase("interface_sha256");j.erase("portable");j.erase("portable_excluded");
        j["format"]="KrnIDL-input/1";
        if(j!=expected)throw Error("IDLGen changed KrnIDL input facts");
        original+=section(payload);
    }
    write_checked(src,original);
    std::vector<std::string> args={r.compiler,"-x","c","-std=c11","-fPIC","-O"+std::to_string(r.optimization),
        "-c",src.string(),"-o",obj.string()};
    if(replay) {
        args.insert(args.begin()+1,{"-iquote",fs::absolute(m.filename).parent_path().string()});
        const auto includes=m.options.at("include_paths").get<std::vector<std::string>>();
        const auto defines=m.options.at("defines").get<std::vector<std::string>>();
        for(auto it=includes.rbegin();it!=includes.rend();++it)args.insert(args.begin()+1,"-I"+*it);
        for(auto it=defines.rbegin();it!=defines.rend();++it)args.insert(args.begin()+1,"-D"+*it);
    }
    run(args);
    if(kind=="archive")run({r.archiver,"rcs",result.string(),obj.string()});
    else if(kind=="object")fs::rename(obj,result);
    else {
        std::string map="{ global: ";
        for(auto& e:m.exports)map+=e.symbol+"; ";
        map+="local: *; };\n";
        auto script=temp.path/"exports.map";write_checked(script,map);
        std::vector<std::string> link={r.compiler,"-shared","-Wl,-z,defs",
            "-Wl,--version-script="+script.string(),obj.string(),"-o",result.string()};
        link.insert(link.end(),r.link_arguments.begin(),r.link_arguments.end());run(link);
        auto validated=tourchstone::dynidl::inspect(result);
        validated.check_host();
    }
    fs::rename(result,fs::absolute(output));
#else
    (void)m;(void)output;(void)kind;(void)r;
    throw Error("native backend currently supports the Linux ELF host");
#endif
}
} // namespace am8::kernir
