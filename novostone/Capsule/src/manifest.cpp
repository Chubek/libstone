#include <capsule/capsule.hpp>
#include <algorithm>
#include <array>
#include <locale>
#include <set>
#include <sstream>

namespace capsule {
namespace {
constexpr std::size_t max_items=4096, max_text=65536, max_stages=64;
constexpr std::string_view recipe_magic="HCAP-RECIPE\x01";
constexpr std::string_view manifest_magic="HCAP-MANIFEST\x01";
constexpr std::string_view bundle_magic="HCAP-BUNDLE\x01";
void require(bool ok,std::string_view what){if(!ok)throw Error(std::string(what));}
void digest(const Digest& d){require(valid_digest(d),"invalid SHA-256 reference");}
void label(std::string_view s){require(!s.empty()&&s.size()<=256,"invalid identifier length");for(unsigned char c:s)require((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c==':'||c=='/',"invalid identifier character");}
void component(const Component& c){label(c.name);label(c.version);digest(c.implementation);}
void names(const std::vector<std::string>& v){require(v.size()<=max_items,"too many names");require(std::is_sorted(v.begin(),v.end())&&std::adjacent_find(v.begin(),v.end())==v.end(),"noncanonical name list");for(auto& x:v)label(x);}
void check_recipe(const Recipe& r){
    for(auto* h:{&r.source,&r.ir,&r.target,&r.toolchain,&r.semantics})digest(*h);
    require(unsigned(r.reproducibility)<=1,"invalid reproducibility mode");require(r.inputs.size()<=max_items&&r.environment.size()<=max_items&&r.stages.size()<=max_stages,"recipe exceeds item limits");
    require(!r.stages.empty(),"empty pass pipeline");
    for(auto& [key,in]:r.inputs){label(key);digest(in.content);require(unsigned(in.category)<=3,"invalid input category");if(in.category==Category::Observation){require(in.epoch>0&&in.target==r.target,"profile epoch or target mismatch");}else require(in.epoch==0&&in.target.empty(),"unexpected observation fields");}
    for(auto& [key,e]:r.environment){label(key);require(e.value.size()<=max_text,"environment value too large");require(e.pinned||e.value.empty(),"excluded environmental value must not be recorded");}
    for(auto& s:r.stages){component(s.pass);component(s.validator);names(s.reads);names(s.environment);require(s.budget.steps>0&&s.budget.steps<=1000000000&&s.budget.bytes>0&&s.budget.bytes<=max_blob,"invalid budget");
        for(auto& n:s.reads){auto i=r.inputs.find(n);require(i!=r.inputs.end(),"undeclared input");require(i->second.category!=Category::Cache,"derived cache is not a trusted semantic input");}
        for(auto& n:s.environment){auto i=r.environment.find(n);require(i!=r.environment.end()&&i->second.pinned,"environment capability not pinned");}
        if(s.guard_checker){component(*s.guard_checker);require(!s.guard.empty()&&std::binary_search(s.reads.begin(),s.reads.end(),s.guard)&&r.inputs.at(s.guard).category==Category::Assumption,"guard must name declared assumption");}else require(s.guard.empty(),"guard checker missing");
        for(auto& n:s.reads)if(r.inputs.at(n).category==Category::Assumption)require(n==s.guard&&s.guard_checker.has_value(),"assumption requires explicit guard");
    }
}
bool accepted(const Recipe& r,Verdict v){return v==Verdict::Proven||(r.allow_bounded&&v==Verdict::Bounded);}
void check_manifest(const Manifest& m){check_recipe(m.recipe);digest(m.output);require(m.steps.size()==m.recipe.stages.size(),"step count mismatch");auto before=m.recipe.ir;
    for(std::size_t i=0;i<m.steps.size();++i){auto& x=m.steps[i];auto& s=m.recipe.stages[i];digest(x.before);digest(x.selected);if(!x.candidate.empty())digest(x.candidate);digest(x.evidence.artifact);require(x.before==before,"broken stage chain");require(unsigned(x.decision)<=2&&unsigned(x.evidence.verdict)<=4,"invalid decision or verdict");require(!x.reason.empty()&&x.reason.size()<=max_text&&!x.evidence.scope.empty()&&x.evidence.scope.size()<=max_text,"missing evidence scope/reason");names(x.inputs);names(x.environment);require(std::includes(s.reads.begin(),s.reads.end(),x.inputs.begin(),x.inputs.end())&&std::includes(s.environment.begin(),s.environment.end(),x.environment.begin(),x.environment.end()),"observed undeclared capability");
        if(x.decision==Decision::Accepted)require(!x.candidate.empty()&&x.selected==x.candidate&&accepted(m.recipe,x.evidence.verdict),"invalid acceptance");else require(x.selected==x.before,"fallback changed IR");before=x.selected;}
    require(before==m.output,"output is not selected chain result");
}
struct Writer {
    Bytes b;std::size_t limit=max_manifest;
    void raw(std::string_view x){require(x.size()<=limit-b.size(),"serialization limit");b.append(x);}
    void u8(std::uint8_t x){char c=char(x);raw({&c,1});}
    void u64(std::uint64_t x){for(int i=56;i>=0;i-=8)u8(std::uint8_t(x>>i));}
    void text(std::string_view x){u64(x.size());raw(x);}
    void list(const std::vector<std::string>& xs){u64(xs.size());for(auto& x:xs)text(x);}
};
struct Reader {
    std::string_view b;
    std::string_view raw(std::size_t n){require(n<=b.size(),"truncated capsule");auto r=b.substr(0,n);b.remove_prefix(n);return r;}
    std::uint8_t u8(){return static_cast<unsigned char>(raw(1)[0]);}
    std::uint64_t u64(){std::uint64_t n=0;for(int i=0;i<8;++i)n=(n<<8)|u8();return n;}
    std::size_t count(std::size_t max){auto n=u64();require(n<=max,"capsule field/count exceeds limit");return std::size_t(n);}
    bool flag(){auto n=u8();require(n<=1,"invalid boolean");return n!=0;}
    std::string_view view(std::size_t max){return raw(count(max));}
    Bytes text(std::size_t max=max_text){return Bytes(view(max));}
    std::vector<std::string> list(){std::vector<std::string> xs;auto n=count(max_items);for(std::size_t i=0;i<n;++i)xs.push_back(text(256));return xs;}
    void magic(std::string_view m){require(raw(m.size())==m,"bad capsule magic/version");}
    void done(){require(b.empty(),"trailing capsule bytes");}
};
void put(Writer& w,const Component& c){w.text(c.name);w.text(c.version);w.text(c.implementation);}
Component get_component(Reader& r){return {r.text(256),r.text(256),r.text(64)};}
void put(Writer& w,const Stage& s){
    put(w,s.pass);put(w,s.validator);
    w.list(s.reads);w.list(s.environment);
    w.u64(s.budget.steps);w.u64(s.budget.bytes);
    w.text(s.guard);w.u8(s.guard_checker.has_value());
    if(s.guard_checker)put(w,*s.guard_checker);
}
void put(Writer& w,const Recipe& r){
    w.text(r.source);w.text(r.ir);w.text(r.target);w.text(r.toolchain);w.text(r.semantics);w.u64(r.revision);w.u64(r.seed);w.u8(unsigned(r.reproducibility));w.u8(r.allow_bounded);
    w.u64(r.inputs.size());for(auto& [k,v]:r.inputs){w.text(k);w.u8(unsigned(v.category));w.text(v.content);w.u64(v.epoch);w.text(v.target);}
    w.u64(r.environment.size());for(auto& [k,v]:r.environment){w.text(k);w.u8(v.pinned);w.text(v.value);}
    w.u64(r.stages.size());for(auto& s:r.stages)put(w,s);
}
Recipe get_recipe(Reader& d){Recipe r;r.source=d.text(64);r.ir=d.text(64);r.target=d.text(64);r.toolchain=d.text(64);r.semantics=d.text(64);r.revision=d.u64();r.seed=d.u64();r.reproducibility=Reproducibility(d.u8());r.allow_bounded=d.flag();
    auto n=d.count(max_items);
    for(std::size_t i=0;i<n;++i){
        auto key=d.text(256);
        require(r.inputs.empty()||r.inputs.rbegin()->first<key,"duplicate or reordered input");
        Input input{Category(d.u8()),d.text(64),d.u64(),d.text(64)};
        r.inputs.emplace_hint(r.inputs.end(),std::move(key),std::move(input));
    }
    n=d.count(max_items);
    for(std::size_t i=0;i<n;++i){
        auto key=d.text(256);
        require(r.environment.empty()||r.environment.rbegin()->first<key,"duplicate or reordered environment property");
        Environment value{d.flag(),d.text()};
        r.environment.emplace_hint(r.environment.end(),std::move(key),std::move(value));
    }
    n=d.count(max_stages);for(std::size_t i=0;i<n;++i){Stage s;s.pass=get_component(d);s.validator=get_component(d);s.reads=d.list();s.environment=d.list();s.budget={d.u64(),d.u64()};s.guard=d.text(256);if(d.flag())s.guard_checker=get_component(d);r.stages.push_back(std::move(s));}
    return r;
}
std::string safe(std::string_view s){
    constexpr char hex[]="0123456789abcdef";
    std::string out="\"";
    for(unsigned char c:s){
        if(c=='"'||c=='\\'){out+='\\';out+=char(c);}
        else if(c<32||c>=127){out+="\\x";out+=hex[c>>4];out+=hex[c&15];}
        else out+=char(c);
    }
    out+='"';
    return out;
}
const char* verdict(Verdict v){switch(v){case Verdict::Unknown:return "unknown";case Verdict::Tested:return "tested";case Verdict::Bounded:return "bounded";case Verdict::Proven:return "proven";case Verdict::Refuted:return "refuted";}return "invalid";}

std::set<Digest> collect_references(const Manifest& m){
    std::set<Digest> refs{m.recipe.source,m.recipe.ir,m.recipe.target,m.recipe.toolchain,m.recipe.semantics,m.output};
    for(auto& [_,v]:m.recipe.inputs)refs.insert(v.content);
    for(auto& stage:m.recipe.stages){
        refs.insert(stage.pass.implementation);
        refs.insert(stage.validator.implementation);
        if(stage.guard_checker)refs.insert(stage.guard_checker->implementation);
    }
    for(auto& step:m.steps){
        refs.insert(step.before);refs.insert(step.selected);refs.insert(step.evidence.artifact);
        if(!step.candidate.empty())refs.insert(step.candidate);
    }
    return refs;
}

void verify_objects(const Store& s,const Manifest& m){
    std::size_t total=0;
    for(auto& id:collect_references(m)){
        auto blob=s.get(id);
        require(blob.size()<=max_bundle-total,"capsule object budget exceeded");
        total+=blob.size();
    }
}
}
Bytes encode(const Recipe& r){check_recipe(r);Writer w;w.raw(recipe_magic);put(w,r);return std::move(w.b);}
Bytes encode(const Manifest& m){check_manifest(m);Writer w;w.raw(manifest_magic);put(w,m.recipe);w.text(m.output);w.u64(m.steps.size());for(auto& x:m.steps){w.text(x.before);w.text(x.candidate);w.text(x.selected);w.u8(unsigned(x.decision));w.u8(unsigned(x.evidence.verdict));w.text(x.evidence.scope);w.u64(x.evidence.checked);w.text(x.evidence.artifact);w.text(x.reason);w.list(x.inputs);w.list(x.environment);}return std::move(w.b);}
Recipe decode_recipe(std::string_view bytes){require(bytes.size()<=max_manifest,"recipe too large");Reader r{bytes};r.magic(recipe_magic);auto v=get_recipe(r);r.done();check_recipe(v);return v;}
Manifest decode_manifest(std::string_view bytes){require(bytes.size()<=max_manifest,"manifest too large");Reader d{bytes};d.magic(manifest_magic);Manifest m;m.recipe=get_recipe(d);m.output=d.text(64);auto n=d.count(max_stages);for(std::size_t i=0;i<n;++i){Step x;x.before=d.text(64);x.candidate=d.text(64);x.selected=d.text(64);x.decision=Decision(d.u8());x.evidence={Verdict(d.u8()),d.text(),d.u64(),d.text(64)};x.reason=d.text();x.inputs=d.list();x.environment=d.list();m.steps.push_back(std::move(x));}d.done();check_manifest(m);return m;}
Digest recipe_id(const Recipe& r){return hash(encode(r));}
Digest pipeline_id(const Recipe& r){check_recipe(r);Writer w;w.raw("HCAP-PIPELINE\x01");w.u64(r.stages.size());for(auto& s:r.stages)put(w,s);return hash(w.b);}
Digest evidence_id(const Manifest& m){check_manifest(m);Writer w;w.raw("HCAP-EVIDENCE\x01");w.u64(m.steps.size());for(auto& x:m.steps){w.text(x.before);w.text(x.candidate);w.text(x.selected);w.u8(unsigned(x.evidence.verdict));w.text(x.evidence.scope);w.u64(x.evidence.checked);w.text(x.evidence.artifact);}return hash(w.b);}
std::vector<Digest> references(const Manifest& m){
    check_manifest(m);
    auto refs=collect_references(m);
    return {refs.begin(),refs.end()};
}
void verify(const Store& s,const Manifest& m){
    (void)encode(m);
    verify_objects(s,m);
}
Digest save(Store& s,const Manifest& m){
    auto encoded=encode(m);
    verify_objects(s,m);
    return s.put(encoded);
}
Manifest load(const Store& s,const Digest& d){
    auto m=decode_manifest(s.get(d));
    verify_objects(s,m);
    return m;
}
Bytes pack(const Store& s,const Digest& id){
    auto encoded=s.get(id);
    auto refs=collect_references(decode_manifest(encoded));
    Writer w;
    w.limit=max_bundle;
    w.raw(bundle_magic);
    w.text(id);w.text(encoded);w.u64(refs.size());
    for(auto& d:refs){w.text(d);w.text(s.get(d));}
    return std::move(w.b);
}
Digest unpack(Store& s,std::string_view b){
    require(b.size()<=max_bundle,"bundle too large");
    Reader r{b};
    r.magic(bundle_magic);
    auto id=r.text(64);
    digest(id);
    auto encoded=r.view(max_manifest);
    require(hash(encoded)==id,"manifest hash mismatch");
    auto refs=collect_references(decode_manifest(encoded));
    require(r.count(refs.size())==refs.size(),"bundle reference count mismatch");

    std::vector<std::pair<std::string_view,std::string_view>> objects;
    objects.reserve(refs.size());
    for(auto& expected:refs){
        auto d=r.view(64);
        require(d==expected,"missing, duplicate or reordered bundle object");
        auto bytes=r.view(max_blob);
        require(hash(bytes)==d,"bundle object hash mismatch");
        objects.emplace_back(d,bytes);
    }
    r.done();

    for(auto& [d,bytes]:objects)require(s.put(bytes)==d,"object publish failed");
    require(s.put(encoded)==id,"manifest publish failed");
    return id;
}
std::string inspect(const Manifest& m){auto encoded=encode(m);std::ostringstream o;o.imbue(std::locale::classic());o<<"capsule "<<hash(encoded)<<"\nrecipe "<<recipe_id(m.recipe)<<"\npipeline "<<pipeline_id(m.recipe)<<"\nevidence-bundle "<<evidence_id(m)<<"\nrevision "<<m.recipe.revision<<" seed "<<m.recipe.seed<<"\nsource "<<m.recipe.source<<"\nir "<<m.recipe.ir<<"\ntarget "<<m.recipe.target<<"\ntoolchain "<<m.recipe.toolchain<<"\nsemantics "<<m.recipe.semantics<<"\nreproducibility "<<(m.recipe.reproducibility==Reproducibility::Bytes?"deterministic":"semantic")<<"\n";
    for(auto& [k,v]:m.recipe.inputs)o<<"input "<<k<<" category="<<std::array<const char*,4>{"semantic","observation","assumption","cache"}[unsigned(v.category)]<<" hash="<<v.content<<" epoch="<<v.epoch<<" target="<<v.target<<'\n';
    for(auto& [k,v]:m.recipe.environment)o<<"environment "<<k<<" "<<(v.pinned?safe(v.value):"excluded")<<'\n';
    for(std::size_t i=0;i<m.steps.size();++i){auto& s=m.recipe.stages[i];auto& x=m.steps[i];o<<"stage "<<i<<' '<<s.pass.name<<'@'<<s.pass.version<<" impl="<<s.pass.implementation<<" validator="<<s.validator.name<<'@'<<s.validator.version<<" impl="<<s.validator.implementation<<"\n  before "<<x.before<<"\n  candidate "<<x.candidate<<"\n  selected "<<x.selected<<"\n  "<<(x.decision==Decision::Accepted?"accepted":x.decision==Decision::Fallback?"fallback":"error")<<" "<<safe(x.reason)<<"\n  "<<verdict(x.evidence.verdict)<<" scope="<<safe(x.evidence.scope)<<" checked="<<x.evidence.checked<<" evidence="<<x.evidence.artifact<<'\n';for(auto& n:x.inputs)o<<"  consumed "<<n<<'\n';for(auto& n:x.environment)o<<"  observed environment "<<n<<'\n';}
    o<<"output "<<m.output<<'\n';return o.str();}
std::string diff(const Manifest& a,const Manifest& b){std::ostringstream o;auto report=[&](std::string_view n,bool same){if(!same)o<<n<<" changed\n";};report("source",a.recipe.source==b.recipe.source);report("IR",a.recipe.ir==b.recipe.ir);report("target",a.recipe.target==b.recipe.target);report("toolchain",a.recipe.toolchain==b.recipe.toolchain);report("semantics",a.recipe.semantics==b.recipe.semantics);report("revision",a.recipe.revision==b.recipe.revision);report("environment",a.recipe.environment==b.recipe.environment);report("inputs/profile/assumptions",a.recipe.inputs==b.recipe.inputs);{std::set<std::string> input_keys,env_keys;for(auto& [k,_]:a.recipe.inputs)input_keys.insert(k);for(auto& [k,_]:b.recipe.inputs)input_keys.insert(k);for(auto& k:input_keys){auto x=a.recipe.inputs.find(k),y=b.recipe.inputs.find(k);report("  input "+k,x!=a.recipe.inputs.end()&&y!=b.recipe.inputs.end()&&x->second==y->second);}for(auto& [k,_]:a.recipe.environment)env_keys.insert(k);for(auto& [k,_]:b.recipe.environment)env_keys.insert(k);for(auto& k:env_keys){auto x=a.recipe.environment.find(k),y=b.recipe.environment.find(k);report("  environment "+k,x!=a.recipe.environment.end()&&y!=b.recipe.environment.end()&&x->second==y->second);}}report("seed",a.recipe.seed==b.recipe.seed);report("reproducibility/validation policy",a.recipe.reproducibility==b.recipe.reproducibility&&a.recipe.allow_bounded==b.recipe.allow_bounded);report("pipeline",a.recipe.stages==b.recipe.stages);for(std::size_t i=0;i<std::max(a.steps.size(),b.steps.size());++i)report("stage "+std::to_string(i),i<a.steps.size()&&i<b.steps.size()&&a.steps[i]==b.steps[i]);report("output",a.output==b.output);auto s=o.str();return s.empty()?"identical\n":s;}
}
