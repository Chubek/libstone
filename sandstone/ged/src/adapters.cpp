#include <ged/adapters.hpp>
#include <algorithm>
#include <limits>
namespace ged {
ImportedProfile::ImportedProfile(edir::adapters::ImportResult r):import_(std::move(r)){}
ImportedProfile ImportedProfile::dsymspec(const ::dsymspec_target& t,edir::adapters::ImportOptions o){return ImportedProfile(edir::adapters::import_dsymspec(t,o));}
ImportedProfile ImportedProfile::load(Source s,const std::filesystem::path& p,edir::adapters::ImportOptions o){
    return ImportedProfile(s==Source::archml?edir::adapters::import_archml(p,o):edir::adapters::import_simple_isa(p,o));
}
Session ImportedProfile::install(Runtime& r,Context c,bool replace)const{
    std::string error;
    if(!edir::resolve_context(import_.profile,c,&error))throw std::invalid_argument(error);
    r.install(import_.profile,replace);return r.open(import_.profile.name,std::move(c));
}
SourceEncoder::SourceEncoder(Session session,const edir::adapters::ImportResult& imported):session_(std::move(session)){
    if(session_.profile()!=imported.profile)throw std::invalid_argument("session is not this imported profile");
    std::map<std::string,std::string,std::less<>> variants;
    for(const auto& v:imported.variants)variants.emplace(v.form_id,v.source_id);
    for(size_t i=0;i<imported.profile.forms.size();++i){
        auto& f=imported.profile.forms[i];
        if(f.availability!=edir::Availability::codec||!edir::active(f,session_.context()))continue;
        auto it=variants.find(f.id);forms_[it==variants.end()?f.id:it->second].push_back(i);
    }
}
SourceEncoder ImportedProfile::bind(Session s)const{return SourceEncoder(std::move(s),import_);}
EncodeResult ImportedProfile::encode(const Session& s,std::string_view id,const NamedOperands& named)const{
    if(s.profile()!=import_.profile){EncodeResult r;r.status=Status::bad_profile;r.message="session is not this imported profile";return r;}
    return bind(s).encode(id,named);
}
EncodeResult SourceEncoder::encode(std::string_view source,const NamedOperands& named)const{
    EncodeResult best;best.status=Status::not_found;best.message="no matching imported codec form";
    auto found=forms_.find(source);if(found==forms_.end())return best;
    std::int32_t rank=std::numeric_limits<std::int32_t>::max();bool ambiguous=false;
    for(auto index:found->second) {
        const auto& f=session_.profile().forms[index];
        std::vector<std::uint64_t> args;size_t used=0;bool valid=true;
        for(const auto& o:f.operands) {
            auto n=named.find(o.name);
            if(n!=named.end()){args.push_back(n->second);++used;}
            else if(o.constant)args.push_back(*o.constant);
            else {valid=false;break;}
        }
        if(!valid||used!=named.size())continue;
        auto r=session_.encode(f.id,args);if(!r)continue;
        if(!best||f.canonical_rank<rank||(f.canonical_rank==rank&&r.bytes.size()<best.bytes.size())){
            rank=f.canonical_rank;best=std::move(r);ambiguous=false;
        }else if(f.canonical_rank==rank&&r.bytes.size()==best.bytes.size()&&r.bytes!=best.bytes)ambiguous=true;
    }
    if(ambiguous){best={};best.status=Status::ambiguous;best.message="multiple imported encodings";}return best;
}
}
