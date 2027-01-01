#include <kernir/backend.hpp>
#include <dynidl/krnidl.hpp>
#include <fstream>
#include <algorithm>
#include <set>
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
// The wrapper has a single fixed C ABI regardless of its target. The
// native compiler, not a guessed libffi aggregate classification, passes
// and returns real C records (including unions). Assert the Shiba layout
// recursively against this compiler before loading any code.
void check_layout(std::string& out,const Json& t,const std::string& expr,unsigned depth=0) {
    if(depth>32||!t.is_object())throw Error("invalid bridge type");
    auto kind=t.at("kind").get<std::string>();
    if(kind=="void")return;
    std::size_t n=0,a=0;
    get_unsigned_field(t,n,"size");get_unsigned_field(t,a,"align");
    if(!n||n>1024*1024||!a||a>alignof(std::max_align_t))throw Error("invalid bridge layout");
    out+="_Static_assert(sizeof("+expr+")=="+std::to_string(n)+
         " && _Alignof(__typeof__("+expr+"))=="+std::to_string(a)+", \"KrnIDL bridge layout mismatch\");\n";
    if(kind=="integer"||kind=="real") {
        auto spelling=t.at("name").get<std::string>();
        if(t.value("boolean",false))spelling="_Bool";
        static const std::set<std::string> valid={"_Bool","char","signed char","unsigned char",
          "short","short int","signed short","signed short int","unsigned short","unsigned short int",
          "int","signed","signed int","unsigned","unsigned int","long","long int","signed long",
          "signed long int","unsigned long","unsigned long int","long long","long long int",
          "signed long long","signed long long int","unsigned long long","unsigned long long int",
          "float","double","long double"};
        if(!valid.contains(spelling))throw Error("unsupported bridge scalar spelling");
        out+="_Static_assert(__builtin_types_compatible_p(__typeof__("+expr+"), "+spelling+
             "), \"KrnIDL bridge scalar type mismatch\");\n";
    } else if(kind=="pointer"||kind=="struct"||kind=="union") {
        out+="_Static_assert(__builtin_classify_type("+expr+")=="+
             std::to_string(kind=="pointer"?5:kind=="struct"?12:13)+
             ", \"KrnIDL bridge C type category mismatch\");\n";
    }
    if(kind=="struct"||kind=="union") {
        const auto& fields=t.at("fields");
        if(!fields.is_array()||fields.empty()||fields.size()>256)throw Error("invalid bridge fields");
        for(const auto& f:fields) {
            auto name=f.at("name").get<std::string>();
            if(!identifier(name))throw Error("invalid bridge field name");
            std::size_t off=0;get_unsigned_field(f,off,"offset");
            out+="_Static_assert(__builtin_offsetof(__typeof__("+expr+"), "+name+")=="+
                 std::to_string(off)+", \"KrnIDL bridge member offset mismatch\");\n";
            check_layout(out,f.at("type"),"("+expr+")."+name,depth+1);
        }
    } else if(kind=="array") {
        check_layout(out,t.at("element"),"("+expr+")[0]",depth+1);
    } else if(kind!="integer"&&kind!="real"&&kind!="pointer")throw Error("unsupported bridge type");
}
std::string bridge_name(const std::string& name) {return "krn_bridge_"+name;}
std::string bridges(const Module& m,const BackendRequest& r) {
    std::string out;
    std::set<std::string> names;
    for(const auto& e:m.exports)names.insert(e.symbol);
    for(const auto& name:r.bridge_exports) {
        auto it=std::find_if(m.exports.begin(),m.exports.end(),[&](const Export& e){return e.name==name;});
        if(it==m.exports.end()||!names.insert(bridge_name(name)).second)
            throw Error("missing or duplicate bridge export: "+name);
        const auto& e=*it;
        if(!e.definition||e.variadic||e.call_abi!="c-default"||e.parameters.size()>8)
            throw Error("unsupported bridge function");
        auto ret=m.nodes[e.node].type.at("abi");
        out+="\nvoid "+bridge_name(name)+"(void *__krn_out, const void *const *__krn_arg) {\n";
        // Keep the callable independent of any parameter name shadowing.
        out+="__typeof__(&"+e.name+") __krn_fn = &"+e.name+";\n";
        if(ret.at("kind")!="void") {
            out+="typedef "+e.result+" __krn_result_type;\n";
            check_layout(out,ret,"*(__krn_result_type*)0");
        }
        for(std::size_t i=0;i<e.parameters.size();++i) {
            const auto& p=e.parameters[i];
            auto declaration=bridge_parameter_declaration(p);
            if(declaration.empty())throw Error("unsupported bridge parameter declarator");
            auto num=std::to_string(i);
            // Each typedef lives inside its own scope; aliasing a byte slot
            // as an arbitrary C object is avoided by a local C union.
            out+="{ typedef "+declaration+";\n";
            check_layout(out,p.type.at("abi"),"*("+p.name+"*)0");
            out+="union { "+p.name+" value; unsigned char bytes[sizeof("+p.name+
                 ")]; } __krn_slot"+num+";\n";
            out+="__builtin_memcpy(__krn_slot"+num+".bytes, __krn_arg["+num+"], sizeof("+p.name+"));\n";
        }
        if(ret.at("kind")!="void")out+="__krn_result_type __krn_value = ";
        out+="__krn_fn(";
        for(std::size_t i=0;i<e.parameters.size();++i) {
            if(i)out+=",";
            out+="__krn_slot"+std::to_string(i)+".value";
        }
        out+=");\n";
        if(ret.at("kind")!="void")out+="__builtin_memcpy(__krn_out, &__krn_value, sizeof(__krn_value));\n";
        for(std::size_t i=0;i<e.parameters.size();++i)out+="}\n";
        out+="}\n";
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
    if(!r.bridge_exports.empty()) {
        if(kind!="shared")throw Error("bridge adapters require a shared library");
        original+=bridges(m,r);
    }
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
        for(const auto& name:r.bridge_exports)map+=bridge_name(name)+"; ";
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
