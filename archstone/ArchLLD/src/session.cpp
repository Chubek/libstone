#include <archlld/session.hpp>
#include <ZethaLOG.hpp>
#include <openssl/sha.h>
#include <algorithm>
#include <cerrno>
#include <functional>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace archlld {
namespace {
namespace log=zetha::log;
constexpr std::size_t max_field=16*1024*1024, max_records=1000000, max_total=512*1024*1024;
[[noreturn]] void fail(const std::string& msg) {throw std::runtime_error("ArchLLD sessions: "+msg);}
void name_check(std::string_view n) {if(n.empty()||n.size()>4096||n.find('\0')!=n.npos) fail("invalid name");}
bool digest_valid(std::string_view d) {
    return d.size()==64 && std::all_of(d.begin(),d.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
}
std::string hash(std::string_view bytes) {
    unsigned char result[SHA256_DIGEST_LENGTH];
    if(!SHA256(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),result)) fail("SHA256 failed");
    constexpr char hex[]="0123456789abcdef";
    std::string out;
    for(auto byte:result){out+=hex[byte>>4];out+=hex[byte&15];}
    return out;
}
struct Guard {
#ifdef _WIN32
    HANDLE fd=INVALID_HANDLE_VALUE;
    OVERLAPPED range{};
    explicit Guard(const std::filesystem::path& path) {
        fd=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                       nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(fd==INVALID_HANDLE_VALUE) fail("cannot open writer lock");
        if(!LockFileEx(fd,LOCKFILE_EXCLUSIVE_LOCK,0,1,0,&range)) {CloseHandle(fd);fail("cannot lock session store");}
    }
    ~Guard(){UnlockFileEx(fd,0,1,0,&range);CloseHandle(fd);}
#else
    int fd=-1;
    explicit Guard(const std::filesystem::path& path) {
        fd=::open(path.c_str(),O_CREAT|O_RDWR|O_CLOEXEC,0600);
        if(fd<0) fail("cannot open writer lock");
        int status;
        do{status=::flock(fd,LOCK_EX);}while(status<0&&errno==EINTR);
        if(status<0){::close(fd);fail("cannot lock session store");}
    }
    ~Guard(){::close(fd);}
#endif
    Guard(const Guard&)=delete;
    Guard& operator=(const Guard&)=delete;
};

struct Writer {
    std::string b="ALLD1";
    void number(std::uint64_t n){for(unsigned i=0;i<8;i++){b+=static_cast<char>(n&255);n>>=8;}}
    void string(std::string_view s){if(s.size()>max_field||b.size()>max_field-s.size()) fail("record too large");number(s.size());b+=s;}
    void map(const std::map<std::string,std::string>& values){number(values.size());for(auto& [key,value]:values){string(key);string(value);}}
    void snapshot(const Snapshot& s){
        string(s.session);number(s.parent);number(s.source);string(s.operation);map(s.inputs);
        number(s.outputs.size());
        for(auto& [key,value]:s.outputs){string(key);string(value.artifact);map(value.dependencies);}
    }
};
struct Reader {
    std::string_view b;
    explicit Reader(std::string_view input):b(input){if(!b.starts_with("ALLD1"))fail("unsupported or invalid record version; use a compatible ArchLLD version or restore a backup");b.remove_prefix(5);}
    std::uint64_t number(){if(b.size()<8)fail("truncated record");std::uint64_t n=0;for(unsigned i=0;i<8;i++)n|=std::uint64_t(static_cast<unsigned char>(b[i]))<<(8*i);b.remove_prefix(8);return n;}
    std::string string(){auto n=number();if(n>max_field||n>b.size())fail("invalid field length");std::string s(b.substr(0,n));b.remove_prefix(n);return s;}
    std::size_t count(){auto n=number();if(n>max_records||n>b.size()/8)fail("invalid count");return static_cast<std::size_t>(n);}
    std::map<std::string,std::string> map(){
        std::map<std::string,std::string> result;
        for(auto n=count();n;n--){auto key=string();auto value=string();if(!result.emplace(std::move(key),std::move(value)).second)fail("duplicate record key");}
        return result;
    }
    Snapshot snapshot(std::uint64_t rev){
        Snapshot s;s.revision=rev;s.session=string();s.parent=number();s.source=number();s.operation=string();s.inputs=map();
        for(auto n=count();n;n--){auto key=string();OutputRecord value{string(),map()};if(!s.outputs.emplace(std::move(key),std::move(value)).second)fail("duplicate output");}
        return s;
    }
};

struct State {
    Guard lock;
    log::ZethaLog journal;
    std::map<std::string,std::string> artifacts;
    std::map<std::uint64_t,Snapshot> revisions;
    std::map<std::string,std::uint64_t> heads;
    std::size_t total=0;
    explicit State(const std::filesystem::path& dir):lock(dir/"writer.lock"){
        auto config=log::Config((dir/"journal").string()).with_sync_mode(log::SyncMode::FsyncOnAppend);
        auto opened=std::filesystem::exists(dir/"journal") ? log::ZethaLog::open(config) : log::ZethaLog::create(config);
        if(std::holds_alternative<log::Error>(opened))fail(std::get<log::Error>(opened).message);
        journal=std::get<log::ZethaLog>(std::move(opened));
        std::uint64_t expected=1;
        auto error=journal.replay([&](const log::Record& r){
            if(r.seq!=expected++||r.seq>max_records||r.payload.size()>max_total-total) fail("journal sequence/size limit");
            total+=r.payload.size();
            Reader reader(std::string_view(reinterpret_cast<const char*>(r.payload.data()),r.payload.size()));
            auto kind=reader.string();
            if(kind=="artifact"){
                auto id=reader.string();auto value=reader.string();
                if(id!=hash(value)||!artifacts.emplace(id,std::move(value)).second)fail("invalid or duplicate artifact");
            }else if(kind=="snapshot"){
                auto s=reader.snapshot(r.seq);validate_event(s);validate_snapshot(s);
                heads[s.session]=s.revision;revisions.emplace(s.revision,std::move(s));
            }else fail("unknown journal record type");
            if(!reader.b.empty())fail("trailing record data");
        });
        if(error)fail(error->message);
        if(expected!=journal.next_sequence())fail("incomplete replay");
    }
    Snapshot head(std::string_view name) const {
        name_check(name);auto it=heads.find(std::string(name));
        if(it==heads.end()){Snapshot s;s.session=name;return s;}return revisions.at(it->second);
    }
    const Snapshot& revision(std::uint64_t rev) const {
        auto it=revisions.find(rev);if(it==revisions.end())fail("unknown revision");return it->second;
    }
    void validate_snapshot(const Snapshot& s) const {
        name_check(s.session);
        auto artifact=[&](std::string_view id){if(!digest_valid(id)||!artifacts.contains(std::string(id))) fail("unknown artifact");};
        for(auto& [key,id]:s.inputs){name_check(key);artifact(id);if(s.outputs.contains(key))fail("input/output name conflict");}
        for(auto& [key,out]:s.outputs){
            name_check(key);artifact(out.artifact);
            for(auto& [dep,id]:out.dependencies){name_check(dep);artifact(id);}
        }
        auto valid=s;if(!SessionStore::invalidate(valid).empty())fail("stale dependencies in snapshot");
        // Topological elimination: no cycles, even if all content IDs match.
        std::set<std::string> done;
        for(auto& [key,id]:s.inputs){(void)id;done.insert(key);}
        std::map<std::string,std::size_t> remaining;
        std::map<std::string,std::vector<std::string>> reverse;
        std::vector<std::string> ready;
        for(auto& [key,out]:s.outputs){
            auto& count=remaining[key];
            for(auto& [dep,id]:out.dependencies){(void)id;if(!done.contains(dep)){++count;reverse[dep].push_back(key);}}
            if(count==0)ready.push_back(key);
        }
        for(std::size_t i=0;i<ready.size();++i)
            for(auto& key:reverse[ready[i]])if(--remaining[key]==0)ready.push_back(key);
        if(ready.size()!=s.outputs.size())fail("cyclic output dependencies");
    }
    void validate_event(const Snapshot& s) const {
        auto previous=head(s.session).revision;
        if(s.operation=="fork"){
            if(previous!=0||s.source==0||s.parent!=s.source)fail("invalid fork event");
            const auto& from=revision(s.source);
            if(from.inputs!=s.inputs||from.outputs!=s.outputs)fail("fork data mismatch");
        }else if(s.operation=="restore"){
            if(!previous||s.parent!=previous||!s.source)fail("invalid restore event");
            const auto& from=revision(s.source);
            if(from.inputs!=s.inputs||from.outputs!=s.outputs)fail("restore data mismatch");
        }else if(s.operation=="commit"){
            if(s.parent!=previous||s.source!=0)fail("invalid commit event");
        }else fail("invalid snapshot operation");
    }
    std::uint64_t append(const Writer& w) {
        if(w.b.size()>max_field||w.b.size()>max_total-total||journal.next_sequence()>max_records)fail("journal size limit");
        auto result=journal.append(w.b);
        if(auto error=std::get_if<log::Error>(&result))fail(error->message);
        total+=w.b.size();
        return std::get<std::uint64_t>(result);
    }
    Snapshot save(Snapshot s) {
        validate_event(s);validate_snapshot(s);
        Writer w;w.string("snapshot");w.snapshot(s);
        s.revision=append(w);return s;
    }
};
} // namespace

SessionStore::SessionStore(std::filesystem::path directory):directory_(std::move(directory)){
    if(directory_.empty())fail("empty directory");
    std::filesystem::create_directories(directory_);
    // Resolve the path now so later caller cwd changes cannot select another DB.
    directory_=std::filesystem::canonical(directory_);
    State checked(directory_);
}
std::string SessionStore::put(std::string_view bytes) const {
    return put_many({bytes}).front();
}
std::vector<std::string> SessionStore::put_many(const std::vector<std::string_view>& values) const {
    for(auto value:values)if(value.size()>max_field-256)fail("artifact too large");
    State state(directory_);std::vector<std::string> ids;ids.reserve(values.size());
    for(auto value:values){
        auto id=hash(value);
        if(auto it=state.artifacts.find(id);it!=state.artifacts.end()){
            if(it->second!=value)fail("SHA256 collision");
        }else{
            Writer w;w.string("artifact");w.string(id);w.string(value);state.append(w);
            state.artifacts.emplace(id,value);
        }
        ids.push_back(std::move(id));
    }
    return ids;
}
std::string SessionStore::get(std::string_view digest) const {
    return get_many({digest}).front();
}
std::vector<std::string> SessionStore::get_many(const std::vector<std::string_view>& digests) const {
    for(auto digest:digests)if(!digest_valid(digest))fail("invalid artifact ID");
    State state(directory_);std::vector<std::string> values;values.reserve(digests.size());
    for(auto digest:digests){
        auto it=state.artifacts.find(std::string(digest));
        if(it==state.artifacts.end())fail("unknown artifact");
        values.push_back(it->second);
    }
    return values;
}
Snapshot SessionStore::head(std::string_view name) const {State state(directory_);return state.head(name);}
Snapshot SessionStore::snapshot(std::uint64_t rev) const {State state(directory_);return state.revision(rev);}
std::vector<Snapshot> SessionStore::history(std::string_view name) const {
    name_check(name);State state(directory_);std::vector<Snapshot> result;
    for(auto& [rev,s]:state.revisions){(void)rev;if(s.session==name)result.push_back(s);}
    return result;
}
Snapshot SessionStore::commit(std::string_view name,std::uint64_t expected,Snapshot next) const {
    State state(directory_);if(state.head(name).revision!=expected)fail("optimistic commit conflict");
    next.session=name;next.parent=expected;next.source=0;next.operation="commit";
    invalidate(next);return state.save(std::move(next));
}
Snapshot SessionStore::fork(std::string_view name,std::uint64_t revision) const {
    State state(directory_);if(state.head(name).revision)fail("session already exists");
    auto s=state.revision(revision);s.session=name;s.source=revision;s.parent=revision;s.operation="fork";
    return state.save(std::move(s));
}
Snapshot SessionStore::restore(std::string_view name,std::uint64_t expected,std::uint64_t revision) const {
    State state(directory_);if(!expected||state.head(name).revision!=expected)fail("optimistic restore conflict");
    auto s=state.revision(revision);s.session=name;s.source=revision;s.parent=expected;s.operation="restore";
    return state.save(std::move(s));
}
SessionDiff SessionStore::compare(const Snapshot& a,const Snapshot& b){
    SessionDiff diff;
    auto compare_maps=[](const auto& x,const auto& y,auto& out){
        std::set<std::string> names;
        for(auto& [key,v]:x){(void)v;names.insert(key);}
        for(auto& [key,v]:y){(void)v;names.insert(key);}
        for(auto& key:names){auto i=x.find(key),j=y.find(key);if(i==x.end()||j==y.end()||i->second!=j->second)out.push_back(key);}
    };
    compare_maps(a.inputs,b.inputs,diff.inputs);compare_maps(a.outputs,b.outputs,diff.outputs);return diff;
}
std::vector<std::string> SessionStore::invalidate(Snapshot& snapshot){
    std::map<std::string,std::vector<std::string>> reverse;
    std::set<std::string> invalid;
    for(auto& [name,out]:snapshot.outputs){
        if(snapshot.inputs.contains(name))fail("input/output name conflict");
        for(auto& [dep,id]:out.dependencies){
            auto i=snapshot.inputs.find(dep);auto o=snapshot.outputs.find(dep);
            if(i!=snapshot.inputs.end()){if(i->second!=id)invalid.insert(name);}
            else if(o!=snapshot.outputs.end()){
                reverse[dep].push_back(name);if(o->second.artifact!=id)invalid.insert(name);
            }else invalid.insert(name);
        }
    }
    std::vector<std::string> queue(invalid.begin(),invalid.end());
    for(std::size_t i=0;i<queue.size();++i)
        for(auto& name:reverse[queue[i]])if(invalid.insert(name).second)queue.push_back(name);
    for(auto& name:invalid)snapshot.outputs.erase(name);
    return {invalid.begin(),invalid.end()};
}
} // namespace archlld
