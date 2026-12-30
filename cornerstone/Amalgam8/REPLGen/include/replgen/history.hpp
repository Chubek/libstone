#pragma once
#include "sdk.hpp"
#include <ZethaSTORAGE.hpp>
#include <charconv>
#include <filesystem>
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
namespace replgen {
class History {
    using DB=zetha::storage::ZethaStorage;
    using Error=zetha::storage::Error;
    std::optional<DB> db_;
    int lock_=-1;
    std::filesystem::path path_;
    std::map<std::string,std::pair<unsigned,unsigned>,std::less<>> entries_;
    unsigned clock_{};
    static constexpr std::size_t max_rows=2048, max_file=32*1024*1024;
    static unsigned number(std::string_view s) {
        unsigned n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);
        if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()) return 0;
        return n;
    }
    void check_write(std::optional<Error> e){if(e)throw std::runtime_error(e->message);}
    void close() noexcept {
        db_.reset();if(lock_>=0){::close(lock_);lock_=-1;}
    }
    static void private_file(const std::filesystem::path& p) {
        struct stat st{};
        if(::lstat(p.c_str(),&st)||!S_ISREG(st.st_mode)||st.st_uid!=::geteuid()||(st.st_mode&077)||st.st_nlink!=1)
            throw std::runtime_error("history file must be a private, owner-owned regular file");
    }
public:
    History()=default; // memory only
    explicit History(std::filesystem::path path):path_(std::move(path)) {
        if(path_.empty())return;
        try {
            // Require an existing private state directory; do not make a public DB.
            struct stat st{};auto parent=path_.parent_path();
            if(parent.empty()||::lstat(parent.c_str(),&st)||!S_ISDIR(st.st_mode)||
               st.st_uid!=::geteuid()||(st.st_mode&077))
                throw std::runtime_error("history requires a private (0700) state directory");
            auto lock=path_.string()+".lock";
            lock_=::open(lock.c_str(),O_CREAT|O_RDWR|O_CLOEXEC|O_NOFOLLOW,0600);
            if(lock_<0||::flock(lock_,LOCK_EX|LOCK_NB))throw std::runtime_error("history is locked");
            private_file(lock);
            if(!std::filesystem::exists(path_)){
                int fd=::open(path_.c_str(),O_CREAT|O_EXCL|O_WRONLY|O_CLOEXEC|O_NOFOLLOW,0600);
                if(fd<0)throw std::runtime_error("cannot create private history");
                ::close(fd);
                auto r=DB::create(path_.string(),{});
                if(auto* e=std::get_if<Error>(&r))throw std::runtime_error(e->message);
                db_.emplace(std::move(std::get<DB>(r)));
            } else {
                private_file(path_);
                if(std::filesystem::file_size(path_)>max_file)throw std::runtime_error("history exceeds size limit");
                auto r=DB::open(path_.string(),{});
                if(auto* e=std::get_if<Error>(&r))throw std::runtime_error(e->message);
                db_.emplace(std::move(std::get<DB>(r)));
            }
            for(auto it=db_->scan_begin();it.valid();it.next()){
                auto row=it.item();if(!row.key.starts_with("h:"))continue;
                auto sep=row.value.find(':');if(sep==row.value.npos||row.key.size()>4098)continue;
                auto count=number(row.value.substr(0,sep)), stamp=number(row.value.substr(sep+1));
                if(!count||!stamp||entries_.size()>=max_rows)continue;
                entries_.emplace(std::string(row.key.substr(2)),std::pair{count,stamp});
                clock_=std::max(clock_,stamp);
            }
        } catch(...) {close();throw;}
    }
    History(const History&)=delete; History& operator=(const History&)=delete;
    ~History(){close();}
    void remember(std::string_view s,std::string_view directive_prefix="@"){
        // Leading whitespace is an explicit private entry; directives are never stored.
        if(s.empty()||s.size()>4096||s.front()==' '||s.front()=='\t'||s.starts_with(directive_prefix)||
            s.find('\0')!=s.npos||clock_==~0u)return;
        if(db_&&std::filesystem::file_size(path_)>max_file-16384)
            throw std::runtime_error("history size limit; use "+std::string(directive_prefix)+"forget or a new database");
        auto key=std::string(s);auto found=entries_.find(key);
        if(found==entries_.end()&&entries_.size()==max_rows){
            auto oldest=std::min_element(entries_.begin(),entries_.end(),[](auto& a,auto& b){return a.second.second<b.second.second;});
            if(db_)check_write(db_->erase("h:"+oldest->first));
            entries_.erase(oldest);
        }
        unsigned count=found==entries_.end()?0:found->second.first;
        count=std::min(count,999999u)+1;
        if(db_)check_write(db_->insert("h:"+key,std::to_string(count)+":"+std::to_string(clock_+1)));
        entries_[key]={count,++clock_};
    }
    std::vector<std::string> recent() const {
        std::vector<std::pair<unsigned,std::string>> sorted;
        for(auto& [key,v]:entries_)sorted.emplace_back(v.second,key);
        std::sort(sorted.rbegin(),sorted.rend());
        std::vector<std::string> out;for(auto& [stamp,key]:sorted)out.push_back(std::move(key));
        return out;
    }
    std::vector<Candidate> suggest(std::string_view prefix) const {
        std::vector<Candidate> out;
        if(prefix.empty())return out;
        for(auto& [key,v]:entries_) if(key.starts_with(prefix)&&key!=prefix)
            out.push_back({{0,prefix.size()},key,key,10.0+std::min(v.first,100u)+double(v.second)/(double(clock_)+1)});
        return rank(prefix,std::move(out));
    }
    void forget(){
        if(db_)for(auto& [key,v]:entries_)check_write(db_->erase("h:"+key));
        entries_.clear();
        // Rewrite the journal to remove logically deleted history. Not secure media erasure.
        if(db_)check_write(db_->defragment());
    }
    void save(const Settings& s){
        if(!db_)return;
        if(std::filesystem::file_size(path_)>max_file-4096)throw std::runtime_error("history size limit");
        std::string v;for(bool b:{s.vi,s.mouse,s.suggestions,s.history,s.highlight})v+=b?'1':'0';
        v+=":"+std::to_string(s.indent);
        check_write(db_->insert("config:v1",v));
    }
    void restore(Settings& s){
        if(!db_)return;auto r=db_->get("config:v1");
        if(auto* e=std::get_if<Error>(&r))throw std::runtime_error(e->message);
        auto v=std::get<std::optional<std::string>>(r);
        if(!v||v->size()<7||(*v)[5]!=':'||v->substr(0,5).find_first_not_of("01")!=v->npos)return;
        s.vi=(*v)[0]=='1';s.mouse=(*v)[1]=='1';s.suggestions=(*v)[2]=='1';s.history=(*v)[3]=='1';s.highlight=(*v)[4]=='1';
        s.indent=std::clamp(number(std::string_view(*v).substr(6)),1u,8u);
    }
};
}
