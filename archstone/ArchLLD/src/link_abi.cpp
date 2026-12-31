#include "link_abi_internal.hpp"
#include <archlld/proof.hpp>
#include <archlld/policy.hpp>
#include <limits>
#include <set>
#include <openssl/sha.h>
using namespace archlld;
namespace archlld::detail {
LinkOptions options(const archlld_options* given){
    auto d=given?*given:archlld_default_options();
    if(d.abi_version!=ARCHLLD_ABI_VERSION||!d.entry||!*d.entry||d.collect<0||d.collect>1||d.relocatable<0||d.relocatable>1||d.proof_required<0||d.proof_required>1)
        throw std::runtime_error("invalid link options");
    LinkOptions o;o.entry=d.entry;o.base=d.base;o.gc_sections=d.collect!=0;o.relocatable=d.relocatable!=0;return o;
}
LinkOptions extended_options(const archlld_link_config* config){
    if(!config)return options(nullptr);
    if(config->abi_version!=ARCHLLD_EMBED_ABI_VERSION||config->struct_size<sizeof(archlld_link_config)||
       config->preserve_debug<0||config->preserve_debug>1||config->alignment_count>4096||
       config->retain_count>4096||config->order_count>4096||
       (config->alignment_count&&!config->alignments)||(config->retain_count&&!config->retain)||(config->order_count&&!config->order))
        throw std::runtime_error("invalid extended link configuration");
    auto o=options(&config->core);o.preserve_debug=config->preserve_debug!=0;
    for(size_t i=0;i<config->alignment_count;++i){auto& a=config->alignments[i];if(!a.section||!*a.section||!o.section_alignment.emplace(a.section,a.alignment).second)throw std::runtime_error("invalid or duplicate section alignment");}
    for(size_t i=0;i<config->retain_count;++i){if(!config->retain[i]||!*config->retain[i])throw std::runtime_error("invalid retained section");o.retain_sections.emplace_back(config->retain[i]);}
    for(size_t i=0;i<config->order_count;++i){if(!config->order[i]||!*config->order[i])throw std::runtime_error("invalid ordered section");o.section_order.emplace_back(config->order[i]);}
    return o;
}
bool extended_proof(const archlld_link_config* config){return config?config->core.proof_required!=0:true;}
std::vector<Input> inputs(const archlld_input* i,size_t n){
    if(!i||!n||n>16384)throw std::runtime_error("input count limit");
    std::vector<Input> v;std::set<std::string> seen;size_t total=0;
    for(size_t j=0;j<n;++j){if(!i[j].name||!seen.insert(i[j].name).second||i[j].size>(512ull<<20)-total)throw std::runtime_error("duplicate input or size limit");total+=i[j].size;v.push_back({i[j].name,input(i[j])});}
    return v;
}
static std::string hex(std::string_view s){
    std::string out;out.reserve(s.size()*2);const char* d="0123456789abcdef";
    for(unsigned char c:s){out+=d[c>>4];out+=d[c&15];}return out;
}
static std::string unhex(std::string_view s){
    if(s.size()%2||s.size()>8u<<20)throw std::runtime_error("bad certificate size");
    auto n=[](char c)->unsigned{if(c>='0'&&c<='9')return unsigned(c-'0');if(c>='a'&&c<='f')return unsigned(c-'a'+10);throw std::runtime_error("bad certificate hex");};
    std::string out;out.reserve(s.size()/2);for(size_t i=0;i<s.size();i+=2)out+=char((n(s[i])<<4)|n(s[i+1]));return out;
}
static std::string digest(const archbfo::Bytes& bytes){
    unsigned char hash[SHA256_DIGEST_LENGTH];SHA256(bytes.data(),bytes.size(),hash);
    return hex(std::string_view(reinterpret_cast<char*>(hash),sizeof(hash)));
}
bool verify_claims(const archbfo::Bytes& bytes,std::string_view wire){
    try{
        if(wire.size()>128u<<20)return false;
        std::istringstream s{std::string(wire)};
        std::string magic,hash,kind,cert;size_t layouts,relocations;
        if(!(s>>magic>>hash>>layouts>>relocations)||magic!="LLXPROOF2"||hash!=digest(bytes)||!layouts||layouts>1024||relocations>100000-layouts)return false;
        auto get=[&](uint64_t offset,unsigned width){return archbfo::read(bytes,offset,width,archbfo::Endian::little);};
        if(bytes.size()<64||get(0,4)!=0x464c457f||get(4,1)!=2||get(5,1)!=1||get(16,2)!=2||get(18,2)!=62||get(54,2)!=56)return false;
        const auto phoff=get(32,8),phnum=get(56,2);if(phnum>1025)return false;
        std::vector<std::pair<LayoutClaim,std::pair<uint64_t,uint64_t>>> segments;
        uint64_t prior=0;
        for(uint64_t j=0;j<phnum;++j){
            auto p=archbfo::add(phoff,archbfo::mul(j,56));
            (void)archbfo::slice(bytes,p,56);auto type=get(p,4);if(type!=1)continue;
            auto start=get(p+16,8),size=get(p+40,8),alignment=get(p+48,8),offset=get(p+8,8),file_size=get(p+32,8),flags=get(p+4,4);
            auto end=archbfo::add(start,size);
            if(!alignment||start%alignment!=offset%alignment||start<prior||file_size>size||(flags&3)==3||offset>bytes.size()||file_size>bytes.size()-offset)return false;
            segments.push_back({{start,size,end,alignment,prior},{offset,file_size}});prior=end;
        }
        if(segments.size()!=layouts)return false;
        for(size_t n=0;n<layouts;++n){
            LayoutClaim q;
            if(!(s>>kind>>q.start>>q.size>>q.end>>q.alignment>>q.prior_end>>cert)||kind!="L")return false;
            auto& expected=segments[n].first;
            if(q.start!=expected.start||q.size!=expected.size||q.end!=expected.end||q.alignment!=expected.alignment||q.prior_end!=expected.prior_end||!verify_layout(q,unhex(cert)))return false;
        }
        std::set<uint64_t> patched;
        for(size_t n=0;n<relocations;++n){
            RelocationClaim q;unsigned pc,sign;uint64_t off;
            if(!(s>>kind>>off>>q.symbol>>q.place>>q.addend>>q.bits>>pc>>sign>>q.encoded>>cert)||kind!="R"||pc>1||sign>1)return false;
            q.pc_relative=pc;q.is_signed=sign;
            if(q.bits!=8&&q.bits!=16&&q.bits!=32&&q.bits!=64)return false;
            auto width=q.bits/8;
            bool mapped=false;
            for(auto& segment:segments){auto [offset,extent]=segment.second;
                if(off>=offset&&off-offset<extent&&width<=extent-(off-offset)&&q.place==archbfo::add(segment.first.start,off-offset))mapped=true;}
            if(!mapped||archbfo::read(bytes,off,width,archbfo::Endian::little)!=q.encoded||!verify_relocation(q,unhex(cert)))return false;
            for(unsigned b=0;b<width;++b)if(!patched.insert(off+b).second)return false;
        }
        return !(s>>kind);
    }catch(...){return false;}
}
void render(LinkResult linked,bool required,archlld_result& r){
    DependencyGraph g;g.vertex("image");
    std::ostringstream o,proof;
    o<<"{\"entry\":"<<linked.entry<<",\"size\":"<<linked.image.size()<<",\"proof_policy\":"<<quote(required?"checked-local":"structural")<<",\"inputs\":[";
    bool comma=false;for(auto& i:linked.inputs){if(comma)o<<',';comma=true;o<<quote(i);g.edge("image","module:"+i,"contains");}
    o<<"],\"segments\":[";comma=false;uint64_t prior_end=0;
    size_t claims=0;
    auto emit_proof=[&](std::string text){if(claims>=100000||proof.tellp()>128u<<20)throw std::runtime_error("proof budget exhausted");proof<<text;++claims;};
    for(auto& s:linked.segments){
        if(comma)o<<',';comma=true;o<<"{\"address\":"<<s.address<<",\"offset\":"<<s.offset<<",\"file_size\":"<<s.file_size<<",\"memory_size\":"<<s.memory_size<<",\"flags\":"<<s.flags<<"}";
        if(required){LayoutClaim q{s.address,s.memory_size,archbfo::add(s.address,s.memory_size),s.alignment,prior_end};auto cert=prove_layout(q);if(!verify_layout(q,cert))throw std::runtime_error("layout proof rejected");std::ostringstream l;l<<"L "<<q.start<<' '<<q.size<<' '<<q.end<<' '<<q.alignment<<' '<<q.prior_end<<' '<<hex(cert)<<"\n";emit_proof(l.str());}
        prior_end=archbfo::add(s.address,s.memory_size);
    }
    o<<"],\"sections\":[";comma=false;
    for(auto& s:linked.sections){
        if(comma)o<<',';comma=true;o<<"{\"module\":"<<quote(s.input)<<",\"name\":"<<quote(s.name)<<",\"index\":"<<s.index<<",\"address\":"<<s.address<<",\"offset\":"<<s.offset<<",\"size\":"<<s.size<<",\"alignment\":"<<s.alignment<<",\"flags\":"<<s.flags<<"}";
        g.edge("module:"+s.input,"section:"+s.input+":"+std::to_string(s.index),"contains");
    }
    o<<"],\"discarded_sections\":[";comma=false;
    for(auto& x:linked.discarded_sections){if(comma)o<<',';comma=true;o<<"{\"input\":"<<quote(x.input)<<",\"name\":"<<quote(x.name)<<",\"index\":"<<x.index<<"}";}
    o<<"],\"symbols\":[";comma=false;
    for(auto& s:linked.symbols){
        if(comma)o<<',';comma=true;o<<"{\"name\":"<<quote(s.name)<<",\"module\":"<<quote(s.input)<<",\"address\":"<<s.address<<",\"size\":"<<s.size<<",\"binding\":"<<s.binding<<"}";
        g.edge("symbol:"+s.name,"module:"+s.input,"defined-by");
    }
    o<<"],\"relocations\":[";comma=false;
    for(auto& s:linked.relocations){
        if(comma)o<<',';comma=true;o<<"{\"module\":"<<quote(s.input)<<",\"symbol\":"<<quote(s.symbol)<<",\"section\":"<<s.section<<",\"offset\":"<<s.offset<<",\"type\":"<<s.type<<",\"place\":"<<s.address<<",\"symbol_address\":"<<s.symbol_address<<",\"encoded\":"<<s.value<<",\"addend\":"<<s.addend<<",\"width\":"<<s.width<<"}";
        g.edge("section:"+s.input+":"+std::to_string(s.section),"symbol:"+s.symbol,"relocates-to");
        if(required){
            auto p=std::find_if(linked.sections.begin(),linked.sections.end(),[&](const auto& x){return x.input==s.input&&x.index==s.section;});
            if(p==linked.sections.end())throw std::runtime_error("missing relocation placement");
            auto off=archbfo::add(p->offset,s.offset);
            RelocationClaim q{s.symbol_address,s.address,s.addend,s.bits,s.pc_relative,s.is_signed,s.value};
            auto cert=prove_relocation(q);
            if(!verify_relocation(q,cert)||archbfo::read(linked.image,off,s.width,archbfo::Endian::little)!=q.encoded)throw std::runtime_error("relocation proof rejected");
            std::ostringstream l;l<<"R "<<off<<' '<<q.symbol<<' '<<q.place<<' '<<q.addend<<' '<<q.bits<<' '<<q.pc_relative<<' '<<q.is_signed<<' '<<q.encoded<<' '<<hex(cert)<<"\n";emit_proof(l.str());
        }
    }
    for(auto& d:linked.dependencies)g.edge("module:"+d.input,"module:"+d.provider,"requires:"+d.symbol);
    o<<"],\"graph_sccs\":"<<g.components().size()<<",\"proof_count\":"<<claims<<"}";
    if(required&&!claims)throw std::runtime_error("no proof claims for this output; use structural mode");
    r.report=o.str();if(required){r.proofs="LLXPROOF2 "+digest(linked.image)+" "+std::to_string(linked.segments.size())+" "+std::to_string(linked.relocations.size())+"\n"+proof.str();if(!verify_claims(linked.image,r.proofs))throw std::runtime_error("proof replay failed");}
    graph(r,g);r.bytes=std::move(linked.image);
}
void build(archlld_context& c,const std::vector<Input>& in,const LinkOptions& opts,bool required,archlld_result& r){render(link(c.registry,in,opts),required,r);}
}
extern "C" int archlld_link(archlld_context* c,const archlld_input* in,size_t n,const archlld_options* opt,archlld_result** out){
    return detail::result(c,out,[&](archlld_result& r){auto o=detail::options(opt);detail::build(*c,detail::inputs(in,n),o,opt?opt->proof_required!=0:true,r);});
}
extern "C" int archlld_verify(archlld_context* c,const archlld_input* in,const char* proof){
    return detail::invoke(c,[&]{if(!in||!proof||!detail::verify_claims(detail::input(*in),proof))throw std::runtime_error("certificate replay failed");});
}

extern "C" int archlld_policy_link(archlld_context* c,const archlld_input* in,size_t n,const archlld_options* opt,const char* lang,const char* source,archlld_result** out){
    return detail::result(c,out,[&](archlld_result& r){
        if(!lang||!source)throw std::runtime_error("missing script");
        auto o=detail::options(opt);auto v=detail::inputs(in,n);
        auto linked=std::string_view(lang)=="ld"?unix_link(c->registry,v,o,ext::parse_ld(source)):script_link(c->registry,v,o,lang,source);
        detail::render(std::move(linked),opt?opt->proof_required!=0:true,r);
    });
}

extern "C" int archlld_transform_link(archlld_context* c,const archlld_input* in,size_t n,const archlld_options* opt,archlld_transform_fn transform,void* user,archlld_result** out){
    return detail::result(c,out,[&](archlld_result& r){
        if(!transform)throw std::runtime_error("missing transformation callback");
        auto o=detail::options(opt);auto originals=detail::inputs(in,n);archlld_result preliminary;
        detail::build(*c,originals,o,false,preliminary);
        const archlld_input* replacement=nullptr;size_t count=0;
        if(transform(user,in,n,preliminary.report.c_str(),&replacement,&count))throw std::runtime_error("transformation provider rejected link");
        detail::build(*c,detail::inputs(replacement,count),o,opt?opt->proof_required!=0:true,r);
    });
}

extern "C" archlld_link_config archlld_default_link_config(){
    return {ARCHLLD_EMBED_ABI_VERSION,sizeof(archlld_link_config),archlld_default_options(),1,nullptr,0,nullptr,0,nullptr,0};
}
extern "C" int archlld_link_ex(archlld_context* c,const archlld_input* in,size_t n,const archlld_link_config* config,archlld_result** out){
    return detail::result(c,out,[&](archlld_result& r){auto o=detail::extended_options(config);detail::build(*c,detail::inputs(in,n),o,detail::extended_proof(config),r);});
}
