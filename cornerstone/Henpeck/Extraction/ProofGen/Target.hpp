#pragma once
#include "Profile.hpp"
#include <functional>
namespace Henpeck::proofgen {
enum class Assurance {
    CanonicalSource, // exact canonical rendering; target implementation trusted
    ParsedModel,     // source parsed back to the checked computation
    CheckedMachine,  // actual machine bytes independently symbolically decoded
    CheckedSource,   // actual textual subset decoded into a replayed HOL equality
    HostValidator    // explicitly installed external validator, trusted host
};
inline const char* assurance_name(Assurance a){
    switch(a){case Assurance::CanonicalSource:return "canonical-source";case Assurance::ParsedModel:return "parsed-model";
        case Assurance::CheckedMachine:return "checked-machine";case Assurance::CheckedSource:return "checked-source";case Assurance::HostValidator:return "host-validator";}
    throw Error("invalid target assurance");
}
using Files=std::map<std::string,std::string,std::less<>>;
struct TargetArtifact {
    std::string target,contract;
    Assurance assurance{Assurance::HostValidator};
    Files files;
};
inline bool operator==(const TargetArtifact& a,const TargetArtifact& b){return a.target==b.target&&a.contract==b.contract&&a.assurance==b.assurance&&a.files==b.files;}
inline bool safe_artifact_name(std::string_view path){
    if(path.empty()||path.size()>256||path.front()=='/'||path.back()=='/'||path.find('\\')!=path.npos||path.find('\0')!=path.npos)return false;
    while(!path.empty()){
        auto slash=path.find('/');auto part=path.substr(0,slash);
        if(part.empty()||part=="."||part=="..")return false;
        for(char c:part)if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.'||c=='-'))return false;
        if(slash==path.npos)break;
        path.remove_prefix(slash+1);
    }
    return true;
}
inline void validate_files(const TargetArtifact& a,Limits l={}){
    require(keyword_valid(a.target),"invalid target name");
    require(a.assurance>=Assurance::CanonicalSource&&a.assurance<=Assurance::HostValidator,"invalid assurance");
    require(!a.contract.empty()&&!a.files.empty(),"empty target artifact");
    bounded(a.contract.size()<=l.bytes&&a.files.size()<=std::min<std::size_t>(l.nodes,256),"target artifact size limit");
    auto remaining=l.bytes-a.contract.size();
    for(auto& [name,bytes]:a.files){
        require(safe_artifact_name(name),"unsafe target artifact path");
        for(auto slash=name.find('/');slash!=name.npos;slash=name.find('/',slash+1))
            require(a.files.find(std::string_view(name).substr(0,slash))==a.files.end(),
                    "target artifact path uses a file as a directory");
        bounded(name.size()<=remaining,"target bytes limit");remaining-=name.size();
        bounded(bytes.size()<=remaining,"target bytes limit");remaining-=bytes.size();
    }
}
using Render=std::function<Files(const Program&,Limits)>;
using Validate=std::function<bool(const Program&,const Files&,Limits)>;
struct Target {
    std::string name,contract;
    Render render;
    Validate validate;
    Assurance assurance{Assurance::HostValidator};
};
class TargetRegistry {
    std::map<std::string,Target,std::less<>> targets_;
    friend TargetRegistry standard_targets_with_profile(const Profile&);
    void insert(Target t){
        require(keyword_valid(t.name)&&!t.contract.empty()&&bool(t.render)&&bool(t.validate),"invalid target registration");
        require(targets_.emplace(t.name,std::move(t)).second,"duplicate target");
    }
public:
    // Public SDK: third-party native callbacks are trusted code. They cannot
    // assign themselves a stronger built-in assurance by setting a field.
    void add(Target t){t.assurance=Assurance::HostValidator;insert(std::move(t));}
    void add_declarative(Profile p){
        verify_profile(p);
        auto name=p.name;auto contract="Declarative typed source; exact parsed-program replay.\n"+describe_profile(p);
        Target t{name,std::move(contract),
          [p](const Program& x,Limits l){return Files{{"program.hp",emit_profile(x,p,l)}};},
          [p](const Program& x,const Files& f,Limits l){auto it=f.find("program.hp");return f.size()==1&&it!=f.end()&&replay_profile(x,it->second,p,l);},
          Assurance::ParsedModel};
        insert(std::move(t));
    }
    const Target& find(std::string_view name)const{
        auto it=targets_.find(name);if(it==targets_.end())throw Error("unknown ProofGen target: "+std::string(name));return it->second;
    }
    std::vector<std::string> names()const{
        std::vector<std::string> out;for(auto& [name,t]:targets_)out.push_back(name);return out;
    }
    TargetArtifact emit(const Program& p,std::string_view name,Limits l={})const{
        verify(p,l);auto& t=find(name);
        bounded(t.contract.size()<=l.bytes,"target contract byte limit");
        TargetArtifact a{t.name,t.contract,t.assurance,t.render(p,l)};
        validate_files(a,l);require(t.validate(p,a.files,l),"target validation failed");return a;
    }
    bool replay(const Program& p,const TargetArtifact& a,Limits l={})const{
        try{
            verify(p,l);validate_files(a,l);auto& t=find(a.target);
            require(t.contract==a.contract&&t.assurance==a.assurance,"target identity/contract mismatch");
            return t.validate(p,a.files,l);
        }catch(const std::exception&){return false;}
    }
};
inline std::string serialize_target(const TargetArtifact& a,Limits l={}){
    validate_files(a,l);wire_detail::Writer w("HPGT1;",l);
    w.field(a.target);w.field(a.contract);w.count(static_cast<std::size_t>(a.assurance));w.count(a.files.size());
    for(auto& [name,bytes]:a.files){w.field(name);w.field(bytes);}return w.take();
}
inline TargetArtifact deserialize_target(std::string_view text,Limits l={}){
    wire_detail::Reader r(text,"HPGT1;",l);TargetArtifact a;
    a.target=r.field();a.contract=r.field();a.assurance=static_cast<Assurance>(r.count(static_cast<std::size_t>(Assurance::HostValidator)));
    auto n=r.count(std::min<std::size_t>(l.nodes,256));for(std::size_t i=0;i<n;++i){auto name=r.field(),bytes=r.field();require(a.files.emplace(std::move(name),std::move(bytes)).second,"duplicate target file");}
    r.end();validate_files(a,l);require(serialize_target(a,l)==text,"noncanonical target artifact");return a;
}
}
