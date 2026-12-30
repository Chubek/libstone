#pragma once
#include "editor.hpp"
#include "history.hpp"
#include <deque>
#include <thread>
#include <mutex>
namespace replgen {
struct Session {
    std::unique_ptr<Language> language;
    Editor editor;
    std::deque<std::string> log;
    std::size_t log_bytes{}, scroll{}, history_index{};
    std::string draft, search, partial_output;
    bool vi_normal{};
    std::atomic_bool cancelled{false};
    struct Job {
        std::mutex lock;
        std::string source;
        std::vector<std::string> chunks;
        std::size_t bytes{};
        bool done{};
        Result result;
    };
    std::shared_ptr<Job> job;
    std::jthread worker;
    bool running() const noexcept {return bool(job);}
    ~Session(){cancelled=true;if(worker.joinable())worker.join();}
    explicit Session(const Factory& make):language(make()){
        if(!language)throw std::runtime_error("language factory returned null");
    }
    void append(std::string_view text) {
        if(text.size()>max_output)text=text.substr(0,max_output);
        while(!text.empty()){
            auto n=text.find('\n');auto piece=text.substr(0,n);
            log.emplace_back(piece);log_bytes+=piece.size()+1;
            if(n==text.npos)break;
            text.remove_prefix(n+1);
        }
        while(log_bytes>max_output||log.size()>2000){log_bytes-=log.front().size()+1;log.pop_front();}
        scroll=std::min(scroll,log.size());
    }
    void stream(std::string_view text) {
        while(!text.empty()){
            auto n=text.find('\n');auto piece=text.substr(0,n);
            partial_output.append(piece.substr(0,max_output-partial_output.size()));
            if(n==text.npos)break;
            if(partial_output.empty())append("\n");else append(partial_output);
            partial_output.clear();text.remove_prefix(n+1);
        }
    }
    void flush_stream(){if(!partial_output.empty()){append(partial_output);partial_output.clear();}}
    void clear_log(){log.clear();partial_output.clear();log_bytes=scroll=0;}
};
struct Tab {
    std::string name;
    std::vector<std::unique_ptr<Session>> panes;
    std::size_t active{};
};
class Workspace {
    Factory make_;
public:
    Settings settings;
    Registry registry;
    History history;
    std::vector<Tab> tabs;
    std::size_t focused{};
    bool quit{}, configuring{};
    std::string status;
    explicit Workspace(Factory make,Settings settings_={},std::filesystem::path db={})
        :make_(std::move(make)),settings(std::move(settings_)),history(std::move(db)){
        if(!make_)throw std::invalid_argument("missing language factory");
        if(!valid_directive_prefix(settings.directive_prefix))throw std::invalid_argument("invalid directive prefix");
        history.restore(settings);new_tab("1");
    }
    Session& current(){return *tabs.at(focused).panes.at(tabs.at(focused).active);}
    void new_tab(std::string title={}){
        if(tabs.size()==16){status="Tab limit reached";return;}
        if(title.empty())title=std::to_string(tabs.size()+1);
        if(title.size()>48)title.resize(48);
        Tab t; t.name=std::move(title);t.panes.push_back(std::make_unique<Session>(make_));
        tabs.push_back(std::move(t));focused=tabs.size()-1;
    }
    void select(std::size_t n){if(n<tabs.size())focused=n;}
    void close_tab(){
        if(tabs.size()==1){quit=true;return;}
        tabs.erase(tabs.begin()+static_cast<std::ptrdiff_t>(focused));
        focused=std::min(focused,tabs.size()-1);
    }
    void split(){
        auto& t=tabs[focused];if(t.panes.size()==2){status="Only two panes per tab";return;}
        t.panes.push_back(std::make_unique<Session>(make_));t.active=1;
    }
    void next_pane(){auto& t=tabs[focused];t.active=(t.active+1)%t.panes.size();}
    void close_pane(){auto& t=tabs[focused];if(t.panes.size()==1){close_tab();return;}t.panes.erase(t.panes.begin()+static_cast<std::ptrdiff_t>(t.active));t.active=0;}
    void recall(Session& s,int delta) {
        if(!settings.history)return;
        auto rows=history.recent();
        if(s.history_index==0)s.draft=s.editor.text;
        if(delta>0)s.history_index=std::min(s.history_index+1,rows.size());
        else if(s.history_index)--s.history_index;
        s.editor.set(s.history_index?rows[s.history_index-1]:s.draft);
    }
    Analysis analyze(Session& s){
        if(s.running()){Analysis a;a.diagnostic="Interpreter busy";return a;}
        try{return checked_analysis(*s.language,s.editor.text);}
        catch(const std::exception& e){Analysis a;a.diagnostic=e.what();return a;}
    }
    std::vector<Candidate> complete(Session& s) {
        if(s.running())return {};
        auto& e=s.editor;
        if(e.text.starts_with(settings.directive_prefix)){
            if(e.caret<settings.directive_prefix.size())return {};
            std::vector<Candidate> out;
            auto p=std::string_view(e.text).substr(settings.directive_prefix.size(),e.caret-settings.directive_prefix.size());
            auto names=registry.names();
            for(auto n:{"help","tab","close","split","next","clear","find","follow","history","forget","config","inspect","debug","quit"})names.emplace_back(n);
            for(auto& n:names)if(n.starts_with(p))out.push_back({{0,e.caret},settings.directive_prefix+n,settings.directive_prefix+n,100});
            return rank(e.text,std::move(out));
        }
        try {
            auto out=s.language->complete(e.text,e.caret);
            auto ext=registry.complete(e.text,e.caret);
            out.insert(out.end(),std::make_move_iterator(ext.begin()),std::make_move_iterator(ext.end()));
            if(settings.suggestions&&e.caret==e.text.size()&&settings.history){
                auto h=history.suggest(e.text);out.insert(out.end(),std::make_move_iterator(h.begin()),std::make_move_iterator(h.end()));
            }
            return rank(e.text,std::move(out));
        }catch(const std::exception& ex){status=ex.what();return {};}
    }
    void config(std::size_t option){
        switch(option){case 0:settings.vi=!settings.vi;break;case 1:settings.mouse=!settings.mouse;break;
            case 2:settings.suggestions=!settings.suggestions;break;case 3:settings.history=!settings.history;break;
            case 4:settings.highlight=!settings.highlight;break;case 5:settings.indent=settings.indent%8+1;break;default:return;}
        try{history.save(settings);}catch(const std::exception& e){status=e.what();}
    }
    void command(Session& s,std::string_view line) {
        auto pos=line.find_first_of(" \t");
        auto name=line.substr(0,pos);
        auto arg=pos==line.npos?std::string_view{}:line.substr(pos+1);
        if(name=="quit"){quit=true;return;}
        if(name=="tab"){
            for(std::size_t i=0;i<tabs.size();++i)if(tabs[i].name==arg){select(i);return;}
            new_tab(std::string(arg));return;
        }
        if(name=="close"){close_pane();return;}
        if(name=="split"){split();return;}
        if(name=="next"){next_pane();return;}
        if(name=="clear"){s.clear_log();return;}
        if(name=="follow"){s.scroll=0;s.search.clear();return;}
        if(name=="find"){s.search=arg;return;}
        if(name=="config"){configuring=true;return;}
        if(name=="help"){
            std::string help;
            for(auto name:{"tab [name]","split","next","close","find TEXT","follow","clear","history","forget","config","inspect","debug COMMAND","quit"}){
                if(!help.empty())help+="  ";
                help+=settings.directive_prefix+name;
            }
            s.append(help);
            s.append("F1 config | F2 split | F3 pane | F4 tab | F5 new tab | F6 close | Ctrl+B select AST | Ctrl+K delete AST | F8 duplicate AST | F9/F10 indent/outdent | Tab complete | Ctrl+Z undo");
            for(auto& n:registry.names())s.append(settings.directive_prefix+n);
            return;
        }
        if(name=="history"){if(settings.history)for(auto& x:history.recent())s.append(x);return;}
        if(name=="forget"){history.forget();for(auto& t:tabs)for(auto& p:t.panes){p->draft.clear();p->history_index=0;}s.append("Suggestion history cleared");return;}
        if(name=="inspect"){auto r=s.language->inspect();s.append(r.text);return;}
        if(name=="debug"){auto r=s.language->debug(arg);s.append((r.ok?"":"Error: ")+r.text);return;}
        DirectiveContext ctx{*s.language,settings,[&](std::string_view x){s.append(x);},s.cancelled};
        auto r=registry.dispatch(ctx,line);if(!r.text.empty())s.append((r.ok?"":"Error: ")+r.text);
    }
    // Returns true only when the buffer was submitted (or a directive ran).
    bool poll(){
        bool dirty=false;
        for(auto& tab:tabs)for(auto& ptr:tab.panes){
            auto& s=*ptr;if(!s.job)continue;
            std::vector<std::string> chunks;bool done;Result result;
            {
                std::scoped_lock lock(s.job->lock);
                chunks.swap(s.job->chunks);done=s.job->done;
                if(done)result=s.job->result;
            }
            for(auto& chunk:chunks)s.stream(chunk);
            dirty=dirty||!chunks.empty();
            if(done){
                if(s.worker.joinable())s.worker.join();
                s.flush_stream();
                if(!result.text.empty())s.append((result.ok?"":"Error: ")+result.text);
                if(result.ok&&!s.cancelled&&settings.history)try{history.remember(s.job->source,settings.directive_prefix);}catch(const std::exception& e){status=e.what();}
                s.job.reset();dirty=true;
            }
        }
        return dirty;
    }
    bool submit(Session& s,bool force=false,bool background=false) {
        if(s.running()){status="Interpreter busy (Ctrl+C cancels)";return false;}
        if(s.editor.text.empty())return false;
        auto source=s.editor.text;
        if(source.starts_with(settings.directive_prefix)&&source.find('\n')==source.npos){
            s.editor.clear();
            try{command(s,std::string_view(source).substr(settings.directive_prefix.size()));}catch(const std::exception& e){status=e.what();}
            return true;
        }
        auto a=analyze(s);
        if(!force&&a.state==ParseState::incomplete){
            s.editor.insert("\n"+std::string(a.indent?a.indent:settings.indent,' '));return false;
        }
        if(a.state!=ParseState::complete){status=a.diagnostic.empty()?"Invalid/incomplete input":a.diagnostic;return false;}
        s.append(settings.prompt+source);s.cancelled=false;
        if(background&&s.language->background_safe()){
            auto job=std::make_shared<Session::Job>();job->source=source;s.job=job;
            try {
                s.worker=std::jthread([job,&s]{
                    Result result;
                    try{
                        result=s.language->evaluate(job->source,{[&](std::string_view bytes){
                            std::scoped_lock lock(job->lock);
                            auto n=std::min(bytes.size(),max_output-job->bytes);
                            if(n){job->chunks.emplace_back(bytes.substr(0,n));job->bytes+=n;}
                        },s.cancelled});
                    }catch(const std::exception& e){result={false,e.what()};}
                    catch(...){result={false,"Unknown evaluation failure"};}
                    std::scoped_lock lock(job->lock);
                    if(job->bytes==max_output)job->chunks.emplace_back("[output truncated]");
                    job->result=std::move(result);job->done=true;
                });
            }catch(...){s.job.reset();throw;}
            s.editor.clear();s.history_index=0;s.scroll=0;return true;
        }
        try{
            std::size_t available=max_output;
            auto r=s.language->evaluate(source,{[&](std::string_view out){
                auto n=std::min(available,out.size());if(n)s.stream(out.substr(0,n));available-=n;
            },s.cancelled});
            s.flush_stream();
            if(!r.text.empty())s.append((r.ok?"":"Error: ")+r.text);
            if(!available)s.append("[output truncated]");
            if(r.ok&&settings.history)try{history.remember(source,settings.directive_prefix);}catch(const std::exception& e){status=e.what();}
        }catch(const std::exception& e){s.flush_stream();s.append(std::string("Error: ")+e.what());}
        s.editor.clear();s.history_index=0;s.scroll=0;return true;
    }
};
}
