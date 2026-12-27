#ifndef SHIBA30_FRONTEND_GRAMMAR_HPP
#define SHIBA30_FRONTEND_GRAMMAR_HPP
#include <shiba30/frontend_providers.hpp>
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
namespace shiba30::frontend {
/* Grammar modules are explicit trusted inputs. Imports are names, not paths;
   embedding clients (or manifests) choose how module bytes are obtained. */
struct tria_grammar_module {
    std::string name, source;
    std::vector<std::string> imports, overrides;
};
struct composed_tria_grammar {
    std::string source, start;
    std::map<std::string,std::string> rule_origins;
};
class tria_grammar_registry {
    struct rule {std::string name, source, module;};
    using rules=std::vector<rule>;
    std::map<std::string,tria_grammar_module> modules_;
    std::size_t module_bytes_=0;
    static constexpr std::size_t source_limit=8u<<20, rule_limit=65536;
    static bool letter(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';}
    static bool digit(char c){return c>='0'&&c<='9';}
    static bool space(char c){return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\v'||c=='\f';}
    static void need(bool ok,const std::string& msg){if(!ok)throw std::invalid_argument("Tria grammar composition: "+msg);}
    static bool module_name(std::string_view s){
        return !s.empty()&&s.size()<=256&&letter(s.front())&&
            std::all_of(s.begin(),s.end(),[](char c){return letter(c)||digit(c)||c=='.'||c=='-';});
    }
    static bool rule_name(std::string_view s){
        return !s.empty()&&s.size()<=256&&letter(s.front())&&
            std::all_of(s.begin(),s.end(),[](char c){return letter(c)||digit(c);});
    }
    static void skip(std::string_view s,std::size_t& p){
        while(p<s.size()){
            if(space(s[p])){++p;continue;}
            if(s[p]=='#'){while(p<s.size()&&s[p]!='\n')++p;continue;}
            break;
        }
    }
    static rules split(const tria_grammar_module& m){
        std::string_view s=m.source;
        need(s.size()<=source_limit&&s.find('\0')==s.npos,m.name+": invalid source size or NUL");
        rules result;std::set<std::string> names;
        std::size_t p=0;
        for(;;){
            skip(s,p);if(p==s.size())break;
            const auto begin=p;
            need(letter(s[p]),m.name+": expected rule identifier at byte "+std::to_string(p));
            while(p<s.size()&&(letter(s[p])||digit(s[p])))++p;
            std::string name(s.substr(begin,p-begin));
            need(rule_name(name),m.name+": invalid rule name");
            need(names.insert(name).second,m.name+": duplicate rule "+name);
            skip(s,p);
            if(s.substr(p,2)=="<-")p+=2;
            else { need(p<s.size()&&s[p]=='=',m.name+": expected assignment for "+name);++p; }
            char quote=0;bool character_class=false,ended=false;
            while(p<s.size()){
                char c=s[p++];
                if(quote||character_class){
                    if(c=='\\'){need(p<s.size(),m.name+": dangling escape in "+name);++p;continue;}
                    if(quote&&c==quote)quote=0;
                    else if(character_class&&c==']')character_class=false;
                    continue;
                }
                if(c=='\''||c=='"'){quote=c;continue;}
                if(c=='['){character_class=true;continue;}
                if(c=='#'){while(p<s.size()&&s[p]!='\n')++p;continue;}
                if(c==';'){ended=true;break;}
            }
            need(ended,m.name+": unterminated rule "+name);
            need(result.size()<rule_limit,m.name+": too many rules");
            result.push_back({std::move(name),std::string(s.substr(begin,p-begin)),m.name});
        }
        return result;
    }
    static void merge(rules& result,const rules& extra,const std::string& importer){
        std::map<std::string,std::size_t> index;
        for(std::size_t i=0;i<result.size();++i)index.emplace(result[i].name,i);
        for(const auto& r:extra){
            auto found=index.find(r.name);
            if(found!=index.end()){
                const auto& previous=result[found->second];
                need(previous.module==r.module&&previous.source==r.source,importer+": ambiguous imported rule "+r.name+
                    " from "+previous.module+" and "+r.module);
            }else{
                need(result.size()<rule_limit,importer+": too many rules");
                index.emplace(r.name,result.size());result.push_back(r);
            }
        }
        std::size_t bytes=0;
        for(const auto& r:result){need(r.source.size()<source_limit-bytes,importer+": combined source limit");bytes+=r.source.size()+1;}
    }
    const rules& resolve(const std::string& name,std::set<std::string>& active,
                  std::map<std::string,rules>& memo,std::size_t& memo_bytes)const {
        if(auto it=memo.find(name);it!=memo.end())return it->second;
        auto found=modules_.find(name);need(found!=modules_.end(),"unknown module "+name);
        need(active.size()<128&&active.insert(name).second,"import cycle/depth at "+name);
        const auto& m=found->second;rules inherited;
        for(const auto& import:m.imports)merge(inherited,resolve(import,active,memo,memo_bytes),name);
        auto local=split(m);
        std::set<std::string> remaining(m.overrides.begin(),m.overrides.end());
        for(const auto& r:local){
            auto old=std::find_if(inherited.begin(),inherited.end(),[&](const rule& x){return x.name==r.name;});
            if(old==inherited.end()){
                need(!remaining.count(r.name),name+": override of missing imported rule "+r.name);
                inherited.push_back(r);
            }else{
                need(remaining.erase(r.name)==1,name+": rule "+r.name+" conflicts with "+old->module+
                    " (declare it explicitly as override)");
                *old=r;
            }
        }
        need(remaining.empty(),name+": unused override declaration");
        rules checked;merge(checked,inherited,name);
        active.erase(name);
        constexpr std::size_t memo_limit=64u<<20;
        for(const auto& r:checked){
            auto cost=r.source.size()+r.module.size()+r.name.size()+sizeof(rule);
            need(cost<=memo_limit-memo_bytes,"resolved module storage limit");memo_bytes+=cost;
        }
        return memo.emplace(name,std::move(checked)).first->second;
    }
public:
    void add(tria_grammar_module m){
        need(module_name(m.name),"invalid module name");
        need(modules_.size()<1024,"too many modules");
        std::set<std::string> imports, overrides;
        for(const auto& name:m.imports)need(module_name(name)&&imports.insert(name).second,"invalid or duplicate import "+name);
        for(const auto& name:m.overrides)need(rule_name(name)&&overrides.insert(name).second,"invalid or duplicate override "+name);
        (void)split(m); // reject malformed declarations before publishing
        need(m.source.size()<=source_limit-module_bytes_,"total module source limit");
        auto name=m.name;auto size=m.source.size();
        need(modules_.emplace(name,std::move(m)).second,"duplicate module "+name);
        module_bytes_+=size;
    }
    composed_tria_grammar compose(const std::string& root,std::string start={})const{
        std::set<std::string> active;std::map<std::string,rules> memo;
        std::size_t memo_bytes=0;
        const auto& resolved=resolve(root,active,memo,memo_bytes);
        need(!resolved.empty(),"empty grammar");
        if(start.empty()){
            const auto local=split(modules_.at(root));
            need(!local.empty(),"an import-only root must select a start rule");
            start=local.front().name;
        }
        composed_tria_grammar out;out.start=std::move(start);
        for(const auto& r:resolved){out.source+=r.source+"\n";out.rule_origins.emplace(r.name,r.module);}
        need(out.rule_origins.count(out.start)>0,"unknown start rule "+out.start);
        return out;
    }
    provider_install parser(std::string name,const std::string& root,std::string start={},
                            provider_limits limits={})const{
        auto composed=compose(root,std::move(start));
        return tria_parser(std::move(name),std::move(composed.source),std::move(composed.start),limits);
    }
};
}
#endif
