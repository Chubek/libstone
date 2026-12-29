#pragma once
#include "DSLGen/DSLGen.hpp"
#include "CCLog/CCLog.hpp"
#include "QuoinTeX/QuoinTeX.hpp"

namespace henpeck::plugins {
// Public generator SDK. Extensions receive a pinned language/theory and
// already replayed obligations by const reference. Their output files remain
// candidates. Only the canonical bundle's evidence files carry proof authority.
class GeneratorRegistry {
public:
    using Generator=std::function<Files(const CompiledLanguage&,const std::vector<Law>&,const p::Policy&)>;
private:
    std::map<std::string,Generator> generators_;
    static bool reserved(std::string_view path){
        if(path=="evidence.json"||path=="semantics.json")return true;
        for(auto suffix:{".fst",".fsp",".fsd",".fhi"}){
            auto n=std::char_traits<char>::length(suffix);
            if(path.size()>=n&&path.substr(path.size()-n)==suffix)return true;
        }
        return false;
    }
public:
    void add(std::string name,Generator callback){
        p::require(ascii_name(name)&&bool(callback)&&generators_.emplace(std::move(name),std::move(callback)).second,
                   "invalid or duplicate generator");
    }
    std::vector<std::string> names()const{
        std::vector<std::string> out;
        for(const auto& item:generators_)out.push_back(item.first);
        return out;
    }
    Files generate(std::string_view name,const CompiledLanguage& model,const std::vector<Law>& laws={},p::Policy policy={})const{
        auto it=generators_.find(std::string(name));
        p::require(it!=generators_.end(),"unknown generator");
        // Prepare trusted metadata BEFORE invoking a native plugin. It may
        // supply identical evidence, but cannot replace or mint these files.
        auto checked=evidence(model,laws,policy);
        auto candidate=it->second(model,laws,policy);
        p::bounded(candidate.size()<=model.limits().nodes,"generator file count limit");
        for(auto& [path,data]:candidate){
            p::require(proof_name(path),"unsafe generator output path");
            if(reserved(path)){
                auto i=checked.find(path);
                p::require(i!=checked.end()&&i->second==data,"generator attempted to alter proof evidence");
            }else{
                p::require(checked.emplace(path,std::move(data)).second,"duplicate generator artifact path");
            }
        }
        bound_bundle(checked,model.limits());return checked;
    }
    static GeneratorRegistry standard(){
        GeneratorRegistry r;
        r.add("DSLGen",[](const CompiledLanguage& m,const std::vector<Law>& laws,const p::Policy& policy){return DSLGen(m).generate(laws,policy);});
        r.add("CCLog",[](const CompiledLanguage& m,const std::vector<Law>& laws,const p::Policy& policy){return CCLog(m).generate(laws,policy);});
        r.add("QuoinTeX",[](const CompiledLanguage& m,const std::vector<Law>& laws,const p::Policy& policy){return QuoinTeX(m.theory(),m.limits()).generate(laws,policy);});
        return r;
    }
};
} // namespace henpeck::plugins
