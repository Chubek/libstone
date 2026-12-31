#include <archcompute/compute.hpp>
#include <ZethaLOG.hpp>
#include <filesystem>
#include <sstream>
#include <stdexcept>
namespace archcompute {
namespace {
namespace log=zetha::log;
constexpr std::size_t max_records=1024, max_record=1u<<20, max_entries=1024;
log::ZethaLog open_log(const std::string& path,bool create){
    if(path.empty())throw std::invalid_argument("empty profile journal path");
    log::Config c(path);c.with_segment_size(2u<<20).with_sync_mode(log::SyncMode::FsyncOnAppend);
    auto opened=std::filesystem::exists(path)?log::ZethaLog::open(c):create?log::ZethaLog::create(c):log::Expected<log::ZethaLog>{log::Error{log::Errc::NotFound,"profile journal missing"}};
    if(auto* e=std::get_if<log::Error>(&opened))throw std::runtime_error(e->message);
    return std::get<log::ZethaLog>(std::move(opened));
}
}
void Engine::save_profiles(const std::string& path) const{
    auto journal=open_log(path,true);if(journal.next_sequence()>max_records)throw std::runtime_error("profile history limit; rotate journal");
    std::ostringstream s;s<<"ACPROFILE1\n";for(auto& [key,v]:profiles_)s<<key<<" "<<v.words<<" "<<v.elapsed_ns<<" "<<v.calls<<"\n";
    auto bytes=s.str();if(bytes.size()>max_record||profiles_.size()>max_entries)throw std::runtime_error("profile snapshot limit");
    auto r=journal.append(bytes);if(auto* e=std::get_if<log::Error>(&r))throw std::runtime_error(e->message);
}
void Engine::load_profiles(const std::string& path){
    auto journal=open_log(path,false);if(journal.next_sequence()>max_records+1)throw std::runtime_error("profile history limit");
    std::map<std::string,Profile> last;
    auto err=journal.replay([&](const log::Record& r){
        if(r.payload.size()>max_record)throw std::runtime_error("profile snapshot limit");
        std::istringstream s(std::string(r.payload.begin(),r.payload.end()));
        std::string magic;if(!std::getline(s,magic)||magic!="ACPROFILE1")throw std::runtime_error("invalid profile schema");
        std::map<std::string,Profile> next;std::string line;
        while(std::getline(s,line)){
            std::istringstream row(line);std::string k,extra;Profile p;
            if(!(row>>k>>p.words>>p.elapsed_ns>>p.calls)||(row>>extra)||k.size()>512||
               !p.words||!p.elapsed_ns||!p.calls||p.words>(std::uint64_t{1}<<61)||
               p.elapsed_ns>(std::uint64_t{1}<<61)||p.calls>(std::uint64_t{1}<<61)||
               next.size()>=max_entries||!next.emplace(k,p).second)throw std::runtime_error("invalid profile entry");
        }last=std::move(next);
    });
    if(err)throw std::runtime_error(err->message);
    profiles_=std::move(last);
}
}
