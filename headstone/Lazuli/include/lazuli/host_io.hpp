#ifndef LAZULI_HOST_IO_HPP
#define LAZULI_HOST_IO_HPP
#include "runtime.hpp"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <cstdlib>
#include <limits>
#include <system_error>
#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#endif
namespace lazuli {
namespace host_io_detail {
namespace fs=std::filesystem;
using Args=std::vector<Value>;
inline std::string path(const Value& v){
    if(!v.is_string())throw Error("expected path String","TypeError");
    auto text=v.as_string();if(text.find('\0')!=text.npos)throw Error("path contains NUL byte","ArgumentError");return text;
}
inline std::size_t count(const Value& v,std::size_t limit){
    auto n=v.as_int();if(n<0||static_cast<std::uint64_t>(n)>limit)throw Error("IO byte limit exceeded","ArgumentError");return static_cast<std::size_t>(n);
}
inline std::size_t byte_limit(const NativeContext& c){return std::min<std::size_t>(c.limits().max_source,16*1024*1024);}
[[noreturn]] inline void io_error(std::string prefix){throw Error(prefix+": "+std::strerror(errno),"IOError");}
struct CloseFile {void operator()(std::FILE* p)const noexcept {if(p)std::fclose(p);}};
struct FileState {
    std::FILE* stream{};
    std::string name;
    bool unlink_on_destroy{}, unlinked{};
    FileState(std::FILE* p,std::string n,bool cleanup=false):stream(p),name(std::move(n)),unlink_on_destroy(cleanup){}
    ~FileState(){if(stream)std::fclose(stream);if(unlink_on_destroy&&!unlinked)std::remove(name.c_str());}
    void close() {
        auto* p=std::exchange(stream,nullptr);if(p&&std::fclose(p))io_error("close");
    }
    void unlink(){
        if(unlinked)return;
        if(std::remove(name.c_str())!=0&&errno!=ENOENT)io_error("unlink");
        unlinked=true;
    }
};
inline std::shared_ptr<FileState> state(const Value& self,bool open=true){
    if(!self.is_object()||(self.class_name()!="File"&&self.class_name()!="IO"&&self.class_name()!="Tempfile")||!self.ptr()->payload)
        throw Error("not an initialized file","IOError");
    auto f=std::static_pointer_cast<FileState>(self.ptr()->payload);
    if(open&&!f->stream)throw Error("closed stream","IOError");
    return f;
}
inline Value handle(std::shared_ptr<FileState> state,std::string cls="File"){
    auto v=Value::instance(std::move(cls));v.ptr()->payload=std::move(state);return v;
}
inline std::string mode(const Args& a,std::size_t at=1){
    if(a.size()<=at)return "rb";
    auto m=path(a[at]);for(auto valid:{"r","rb","r+","rb+","r+b","w","wb","w+","wb+","w+b","a","ab","a+","ab+","a+b"})
        if(m==valid)return m;
    throw Error("unsupported file mode","ArgumentError");
}
inline Value open_file(NativeContext& c,const Args& a,const Value& block={}){
    require_capability(c,Capability::Filesystem);arity(a,1,2);
    auto name=path(a[0]),flags=mode(a);auto* p=std::fopen(name.c_str(),flags.c_str());
    if(!p)io_error("open "+name);
    std::unique_ptr<std::FILE,CloseFile> guard(p);
    auto f=std::make_shared<FileState>(p,name);guard.release();
    auto v=handle(f);
    if(block.is_nil())return v;
    struct Close {std::shared_ptr<FileState> f;~Close(){if(f->stream){std::fclose(f->stream);f->stream=nullptr;}}} close{f};
    auto result=c.yield(block,{v});f->close();return result;
}
inline Value read(NativeContext& c,const Value& self,const Args& a){
    arity(a,0,1);auto f=state(self);require_capability(c,Capability::Filesystem);
    auto limit=byte_limit(c);bool all=a.empty()||a[0].is_nil();auto n=all?limit:count(a[0],limit);
    std::string out;out.reserve(std::min<std::size_t>(n,4096));char buf[4096];
    while(out.size()<n){c.tick();auto size=std::min(n-out.size(),sizeof buf);auto got=std::fread(buf,1,size,f->stream);out.append(buf,got);if(got<size){if(std::ferror(f->stream))io_error("read");break;}}
    if(all&&out.size()==limit){int extra=std::fgetc(f->stream);if(extra!=EOF){std::ungetc(extra,f->stream);throw Error("IO byte limit exceeded","RangeError");}if(std::ferror(f->stream))io_error("read");}
    if(!all&&n&&out.empty()&&std::feof(f->stream))return {};
    return Value::string(std::move(out));
}
inline Value line(NativeContext& c,const Value& self,const Args& a){
    arity(a,0,1);auto f=state(self);require_capability(c,Capability::Filesystem);
    auto delim=a.empty()?std::string("\n"):path(a[0]);if(delim.empty())throw Error("paragraph mode not supported","NotImplementedError");
    std::string out;
    while(true){
        c.tick();int byte=std::fgetc(f->stream);if(byte==EOF){if(std::ferror(f->stream))io_error("gets");break;}
        out+=static_cast<char>(byte);if(out.size()>byte_limit(c))throw Error("line size exceeds limit","RangeError");if(out.ends_with(delim))break;
    }
    return out.empty()?Value{}:Value::string(std::move(out));
}
inline Value write(NativeContext& c,const Value& self,const Args& a){
    auto f=state(self);require_capability(c,Capability::Filesystem);
    std::size_t total=0;
    for(auto& val:a){
        auto text=val.is_string()?val.as_string():c.invoke(val,"to_s",{}).as_string();
        if(text.size()>byte_limit(c)-total)throw Error("write exceeds byte limit","RangeError");
        std::size_t at=0;
        while(at<text.size()){c.tick();auto wanted=std::min<std::size_t>(4096,text.size()-at);auto n=std::fwrite(text.data()+at,1,wanted,f->stream);if(!n)io_error("write");at+=n;}
        total+=text.size();
    }
    return Value(static_cast<std::int64_t>(total));
}
inline std::string tmpdir(NativeContext& c){
    require_capability(c,Capability::Filesystem);
    if(c.capability(Capability::Environment)){
        std::error_code e;auto p=fs::temp_directory_path(e);if(!e)return p.string();
    }
#if defined(__unix__) || defined(__APPLE__)
    return "/tmp";
#else
    throw Error("temporary directory requires environment capability","SecurityError");
#endif
}
inline std::string template_name(NativeContext& c,const Args& a){
    arity(a,0,2);auto prefix=a.empty()||a[0].is_nil()?std::string("lazuli-"):path(a[0]);
    if(prefix.empty()||prefix.find_first_of("/\\")!=prefix.npos||prefix.size()>128)throw Error("invalid temporary basename","ArgumentError");
    auto dir=a.size()==2&&!a[1].is_nil()?path(a[1]):tmpdir(c);
    return (fs::path(dir)/(prefix+"XXXXXX")).string();
}
inline Value temp_file(NativeContext& c,const Args& a,const Value& block,bool create){
    require_capability(c,Capability::Filesystem);
#if defined(__unix__) || defined(__APPLE__)
    auto name=template_name(c,a);std::vector<char> bytes(name.begin(),name.end());bytes.push_back('\0');
    auto fd=::mkstemp(bytes.data());if(fd<0)io_error("mkstemp");
    std::string actual(bytes.data());auto* p=::fdopen(fd,"w+b");
    if(!p){::close(fd);::unlink(actual.c_str());io_error("fdopen");}
    std::unique_ptr<std::FILE,CloseFile> guard(p);
    std::shared_ptr<FileState> f;
    try{f=std::make_shared<FileState>(p,actual,!create||!block.is_nil());}
    catch(...){::unlink(actual.c_str());throw;}
    guard.release();auto v=handle(f,create?"File":"Tempfile");
    if(block.is_nil())return v;
    struct Cleanup{std::shared_ptr<FileState> f;~Cleanup(){if(f->stream){std::fclose(f->stream);f->stream=nullptr;}if(f->unlink_on_destroy&&!f->unlinked){std::remove(f->name.c_str());f->unlinked=true;}}} cleanup{f};
    auto result=c.yield(block,{v});f->close();if(f->unlink_on_destroy)f->unlink();return result;
#else
    (void)a;(void)block;(void)create;throw Error("Tempfile POSIX backend unavailable","NotImplementedError");
#endif
}
inline void instance_methods(Registry& r,const std::string& cls){
    r.method(cls,"read",[](NativeContext& c,const Value& s,const Args& a,const Value&){return read(c,s,a);});
    r.method(cls,"gets",[](NativeContext& c,const Value& s,const Args& a,const Value&){return line(c,s,a);});
    r.method(cls,"readline",[](NativeContext& c,const Value& s,const Args& a,const Value&){auto v=line(c,s,a);if(v.is_nil())throw Error("end of file reached","EOFError");return v;});
    r.method(cls,"readlines",[](NativeContext& c,const Value& s,const Args& a,const Value&){
        Args out;std::size_t bytes=0;for(;;){auto l=line(c,s,a);if(l.is_nil())break;if(out.size()>=c.limits().max_collection||l.as_string().size()>byte_limit(c)-bytes)throw Error("readlines limit","RangeError");bytes+=l.as_string().size();out.push_back(l);}return Value::array(out);
    });
    r.method(cls,"each_line",[](NativeContext& c,const Value& s,const Args& a,const Value& b){
        if(b.is_nil())throw Error("Enumerator unsupported for this IO profile","NotImplementedError");
        for(;;){auto l=line(c,s,a);if(l.is_nil())break;c.yield(b,{l});}return s;
    });
    r.method(cls,"write",[](NativeContext& c,const Value& s,const Args& a,const Value&){return write(c,s,a);});
    r.method(cls,"<<",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,1,1);write(c,s,a);return s;});
    r.method(cls,"puts",[](NativeContext& c,const Value& s,const Args& a,const Value&){
        if(a.empty())write(c,s,{Value::string("\n")});
        for(auto& x:a){auto v=x.is_nil()?std::string{}:c.invoke(x,"to_s",{}).as_string();if(!v.ends_with("\n"))v+='\n';write(c,s,{Value::string(std::move(v))});}return Value{};
    });
    r.method(cls,"close",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);state(s,false)->close();return Value{};});
    r.method(cls,"closed?",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);return Value(!state(s,false)->stream);});
    r.method(cls,"path",[](NativeContext&,const Value& s,const Args& a,const Value&){arity(a,0,0);auto f=state(s,false);return f->unlinked?Value{}:Value::string(f->name);});
    r.method(cls,"flush",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);if(std::fflush(state(s)->stream))io_error("flush");return s;});
    r.method(cls,"rewind",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);auto f=state(s);if(std::fseek(f->stream,0,SEEK_SET))io_error("rewind");return Value(0);});
    for(auto name:{"pos","tell"})r.method(cls,name,[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);auto n=std::ftell(state(s)->stream);if(n<0)io_error("tell");return Value(static_cast<std::int64_t>(n));});
    r.method(cls,"seek",[](NativeContext& c,const Value& s,const Args& a,const Value&){
        arity(a,1,2);require_capability(c,Capability::Filesystem);auto offset=a[0].as_int();auto whence=a.size()==2?a[1].as_int():0;
        if(offset<std::numeric_limits<long>::min()||offset>std::numeric_limits<long>::max()||whence<0||whence>2)throw Error("invalid seek","ArgumentError");
        if(std::fseek(state(s)->stream,static_cast<long>(offset),whence==0?SEEK_SET:whence==1?SEEK_CUR:SEEK_END))io_error("seek");return Value(0);
    });
    r.method(cls,"eof?",[](NativeContext& c,const Value& s,const Args& a,const Value&){
        arity(a,0,0);require_capability(c,Capability::Filesystem);auto f=state(s);int byte=std::fgetc(f->stream);if(byte==EOF){if(std::ferror(f->stream))io_error("eof?");return Value(true);}if(std::ungetc(byte,f->stream)==EOF)io_error("ungetc");return Value(false);
    });
}
inline void tempfile_feature(Registry& r){
    r.constant("Tempfile",Value::class_ref("Tempfile"));instance_methods(r,"Tempfile");
    r.method("Class:Tempfile","new",[](NativeContext& c,const Value&,const Args& a,const Value& b){return temp_file(c,a,b,false);});
    r.method("Class:Tempfile","open",[](NativeContext& c,const Value&,const Args& a,const Value& b){return temp_file(c,a,b,false);});
    r.method("Class:Tempfile","create",[](NativeContext& c,const Value&,const Args& a,const Value& b){return temp_file(c,a,b,true);});
    for(auto name:{"unlink","delete"})r.method("Tempfile",name,[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);state(s,false)->unlink();return Value{};});
    r.method("Tempfile","close!",[](NativeContext& c,const Value& s,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);auto f=state(s,false);f->close();f->unlink();return Value{};});
}
}
inline void install_host_io(Registry& r){
    using namespace host_io_detail;
    r.constant("File",Value::class_ref("File"));r.constant("Dir",Value::class_ref("Dir"));
    r.constant("IO",Value::class_ref("IO"));r.constant("ENV",Value::instance("Environment"));
    for(auto cls:{"IO","File"})instance_methods(r,cls);
    for(auto name:{"open","new"})r.method("Class:File",name,[](NativeContext& c,const Value&,const Args& a,const Value& b){return open_file(c,a,b);});
    r.method("Class:File","read",[](NativeContext& c,const Value&,const Args& a,const Value&){
        arity(a,1,3);auto v=open_file(c,{a[0]});auto f=state(v);
        if(a.size()==3){auto off=a[2].as_int();if(off<0||off>std::numeric_limits<long>::max())throw Error("invalid offset","ArgumentError");if(std::fseek(f->stream,static_cast<long>(off),SEEK_SET))io_error("seek");}
        auto value=read(c,v,a.size()>=2?Args{a[1]}:Args{});f->close();return value;
    });
    r.method("Class:File","write",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,2,2);auto v=open_file(c,{a[0],Value::string("wb")});auto n=write(c,v,{a[1]});state(v)->close();return n;});
    for(auto name:{"exist?","exists?","file?","directory?","size?"})r.method("Class:File",name,[name](NativeContext& c,const Value&,const Args& a,const Value&){
        require_capability(c,Capability::Filesystem);arity(a,1,1);std::error_code ec;auto p=path(a[0]);std::string_view op=name;
        if(op=="size?"){auto n=fs::file_size(p,ec);return !ec&&n?Value::integer(BigInt(std::to_string(n))):Value{};}
        return Value(op=="file?"?fs::is_regular_file(p,ec):op=="directory?"?fs::is_directory(p,ec):fs::exists(p,ec));
    });
    r.method("Class:File","size",[](NativeContext& c,const Value&,const Args& a,const Value&){require_capability(c,Capability::Filesystem);arity(a,1,1);auto n=fs::file_size(path(a[0]));return Value::integer(BigInt(std::to_string(n)));});
    for(auto name:{"basename","dirname","extname"})r.method("Class:File",name,[name](NativeContext&,const Value&,const Args& a,const Value&){
        arity(a,1,1);auto p=fs::path(path(a[0]));std::string_view op=name;
        if(op=="basename"){auto raw=path(a[0]);while(raw.size()>1&&raw.ends_with("/"))raw.pop_back();return Value::string(raw=="/"?raw:fs::path(raw).filename().string());}
        if(op=="extname")return Value::string(p.extension().string());
        auto parent=p.parent_path();return Value::string(parent.empty()?".":parent.string());
    });
    r.method("Class:File","join",[](NativeContext&,const Value&,const Args& a,const Value&){std::string p;bool first=true;for(auto& part:a){auto q=path(part);if(first){p=q;first=false;continue;}if(p.empty()||p.back()!='/')p+='/';while(q.starts_with("/"))q.erase(q.begin());p+=q;}return Value::string(p);});
    r.method("Class:File","expand_path",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,2);require_capability(c,Capability::Filesystem);auto p=fs::path(path(a[0]));if(a.size()==2&&!p.is_absolute())p=fs::path(path(a[1]))/p;return Value::string(fs::absolute(p).lexically_normal().string());});
    for(auto name:{"delete","unlink"})r.method("Class:File",name,[](NativeContext& c,const Value&,const Args& a,const Value&){
        require_capability(c,Capability::Filesystem);for(auto& x:a){c.tick();auto p=path(x);std::error_code e;if(fs::is_directory(fs::symlink_status(p,e))||!fs::remove(p,e))throw Error("cannot unlink "+p,"IOError");}return Value(static_cast<std::int64_t>(a.size()));
    });
    r.method("Class:File","rename",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,2,2);require_capability(c,Capability::Filesystem);fs::rename(path(a[0]),path(a[1]));return Value(0);});
    for(auto name:{"pwd","getwd"})r.method("Class:Dir",name,[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,0,0);require_capability(c,Capability::Filesystem);return Value::string(fs::current_path().string());});
    for(auto name:{"entries","children"})r.method("Class:Dir",name,[name](NativeContext& c,const Value&,const Args& a,const Value&){
        require_capability(c,Capability::Filesystem);arity(a,1,1);Args out;if(std::string_view(name)=="entries")out={Value::string("."),Value::string("..")};
        for(auto& e:fs::directory_iterator(path(a[0]))){c.tick();if(out.size()>=c.limits().max_collection)throw Error("directory entry limit","RangeError");out.push_back(Value::string(e.path().filename().string()));}return Value::array(out);
    });
    r.method("Class:Dir","exist?",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,1);require_capability(c,Capability::Filesystem);std::error_code ec;return Value(fs::is_directory(path(a[0]),ec));});
    r.method("Class:Dir","mkdir",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,1);require_capability(c,Capability::Filesystem);if(!fs::create_directory(path(a[0])))throw Error("directory exists","IOError");return Value(0);});
    for(auto name:{"rmdir","delete","unlink"})r.method("Class:Dir",name,[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,1);require_capability(c,Capability::Filesystem);auto p=path(a[0]);if(!fs::is_directory(fs::symlink_status(p))||!fs::remove(p))throw Error("not an empty directory","IOError");return Value(0);});
    r.method("Environment","[]",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,1);require_capability(c,Capability::Environment);auto key=path(a[0]);const char* v=std::getenv(key.c_str());return v?Value::string(v):Value{};});
    r.method("Environment","key?",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,1,1);require_capability(c,Capability::Environment);return Value(std::getenv(path(a[0]).c_str())!=nullptr);});
    r.feature("tempfile",tempfile_feature);
    r.feature("tmpdir",[](Registry& f){
        f.method("Class:Dir","tmpdir",[](NativeContext& c,const Value&,const Args& a,const Value&){arity(a,0,0);return Value::string(tmpdir(c));});
        f.method("Class:Dir","mktmpdir",[](NativeContext& c,const Value&,const Args& a,const Value& b){
            require_capability(c,Capability::Filesystem);
#if defined(__unix__) || defined(__APPLE__)
            auto name=template_name(c,a);std::vector<char> bytes(name.begin(),name.end());bytes.push_back('\0');auto* result=::mkdtemp(bytes.data());if(!result)io_error("mkdtemp");
            std::string created(result);if(b.is_nil())return Value::string(created);
            struct Remove {std::string path;~Remove(){std::error_code ignored;fs::remove_all(path,ignored);}}cleanup{created};
            return c.yield(b,{Value::string(created)});
#else
            (void)a;(void)b;throw Error("POSIX mkdtemp unavailable","NotImplementedError");
#endif
        });
    });
}
}
#endif
