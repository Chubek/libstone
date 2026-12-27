#include <ged/adapters.hpp>
#include <algorithm>
#include <limits>
namespace ged {
ImportedProfile::ImportedProfile(edir::adapters::ImportResult r):import_(std::move(r)){}
ImportedProfile ImportedProfile::load(Source s,const std::filesystem::path& p,edir::adapters::ImportOptions o){
    return ImportedProfile(s==Source::archml?edir::adapters::import_archml(p,o):edir::adapters::import_simple_isa(p,o));
}
Session ImportedProfile::install(Runtime& r,Context c,bool replace)const{
    std::string error;
    if(!edir::resolve_context(import_.profile,c,&error))throw std::invalid_argument(error);
    r.install(import_.profile,replace);return r.open(import_.profile.name,std::move(c));
}
EncodeResult ImportedProfile::encode(const Session& s,std::string_view source,const NamedOperands& named)const{
    EncodeResult best;best.status=Status::not_found;best.message="no matching imported codec form";
    if(s.profile()!=import_.profile){best.status=Status::bad_profile;best.message="session is not this imported profile";return best;}
    std::int32_t rank=std::numeric_limits<std::int32_t>::max();bool ambiguous=false;
    for(const auto& f:import_.profile.forms) {
        auto it=std::find_if(import_.variants.begin(),import_.variants.end(),[&](const auto& v){return v.form_id==f.id;});
        const auto& id=it==import_.variants.end()?f.id:it->source_id;
        if(id!=source||f.availability!=edir::Availability::codec||!edir::active(f,s.context()))continue;
        std::vector<std::uint64_t> args;size_t used=0;bool valid=true;
        for(const auto& o:f.operands) {
            auto n=named.find(o.name);
            if(n!=named.end()){args.push_back(n->second);++used;}
            else if(o.constant)args.push_back(*o.constant);
            else {valid=false;break;}
        }
        if(!valid||used!=named.size())continue;
        auto r=s.encode(f.id,args);if(!r)continue;
        if(!best||f.canonical_rank<rank||(f.canonical_rank==rank&&r.bytes.size()<best.bytes.size())){
            rank=f.canonical_rank;best=std::move(r);ambiguous=false;
        }else if(f.canonical_rank==rank&&r.bytes.size()==best.bytes.size()&&r.bytes!=best.bytes)ambiguous=true;
    }
    if(ambiguous){best={};best.status=Status::ambiguous;best.message="multiple imported encodings";}return best;
}
}
