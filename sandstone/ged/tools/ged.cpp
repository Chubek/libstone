#include <ged/GED.hpp>
#ifdef GED_HAVE_ADAPTERS
#include <ged/adapters.hpp>
#endif
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
namespace {
std::uint64_t number(std::string_view s){
    bool neg=s.starts_with('-');if(neg)s.remove_prefix(1);
    int base=10;if(s.starts_with("0x")){s.remove_prefix(2);base=16;}
    uint64_t v=0;auto [end,ec]=std::from_chars(s.data(),s.data()+s.size(),v,base);
    if(s.empty()||ec!=std::errc{}||end!=s.data()+s.size()||(neg&&v>uint64_t(INT64_MAX)+1))throw std::invalid_argument("invalid integer");
    return neg?uint64_t(0)-v:v;
}
ged::Bytes unhex(std::string_view s){
    if(s.size()%2)throw std::invalid_argument("odd hex length");
    ged::Bytes v;for(size_t i=0;i<s.size();i+=2){unsigned x=0;auto [p,e]=std::from_chars(s.data()+i,s.data()+i+2,x,16);if(e!=std::errc{}||p!=s.data()+i+2)throw std::invalid_argument("bad hex");v.push_back(uint8_t(x));}return v;
}
void hex(const ged::Bytes& v){for(auto b:v)std::cout<<std::hex<<std::setfill('0')<<std::setw(2)<<unsigned(b);std::cout<<std::dec<<'\n';}
void decoded(const ged::DecodeResult& r){
    if(!r)throw std::runtime_error(std::string(edir::status_name(r.status))+": "+r.message);
    std::cout<<r.form_id;for(auto v:r.operands)std::cout<<' '<<v;std::cout<<" ["<<r.consumed<<"]\n";
}
void encoded(const ged::EncodeResult& r){
    if(!r)throw std::runtime_error(std::string(edir::status_name(r.status))+": "+r.message);
    if(!r.fixups.empty())throw std::runtime_error("unresolved fixups");
    hex(r.bytes);
}
void usage(){
    std::cerr<<"ged [--mode MODE] [--feature FEATURE] [--no-defaults] [--cache N] [--byte-table] COMMAND PROFILE ...\n"
      "  PROFILE: EDIR JSON/binary file or ref:rv64-mini (see references)\n"
      "  references | inspect PROFILE | forms PROFILE\n"
      "  encode PROFILE FORM VALUE... | mnemonic PROFILE MNEMONIC VALUE...\n"
      "  decode PROFILE HEX | stream PROFILE FILE [OFFSET]\n"
      "  reencode PROFILE HEX exact|canonical\n"
      "  relocate PROFILE FORM ADDRESS BINDING... -- SYMBOL=ADDRESS...\n"
      "  BINDING is integer or @SYMBOL (zero addend)\n"
      "  import archml|isa SOURCE OUTPUT.edir [--binary]\n";
}
}
int main(int argc,char** argv){
    try{
        ged::Context c;ged::Limits limits;
        int i=1;auto get=[&]()->std::string_view{if(i>=argc)throw std::invalid_argument("missing argument");return argv[i++];};
        while(i<argc&&std::string_view(argv[i]).starts_with("--")){
            auto flag=get();if(flag=="--mode")c.mode=get();else if(flag=="--feature")c.features.emplace_back(get());
            else if(flag=="--no-defaults")c.use_defaults=false;else if(flag=="--cache")limits.decode_cache_entries=number(get());else if(flag=="--byte-table")limits.byte_table=true;
            else throw std::invalid_argument("unknown option");
        }
        auto cmd=get();
        if(cmd=="references"){for(auto& n:edir::reference_profiles())std::cout<<n<<'\n';return 0;}
        if(cmd=="import"){
#ifdef GED_HAVE_ADAPTERS
            auto kind=get();auto source=get();auto dest=get();
            if(kind!="archml"&&kind!="isa")throw std::invalid_argument("bad import type");
            bool binary=false;if(i<argc){if(get()!="--binary")throw std::invalid_argument("unknown import option");binary=true;}if(i!=argc)throw std::invalid_argument("unexpected import argument");
            auto p=ged::ImportedProfile::load(kind=="archml"?ged::Source::archml:ged::Source::simple_isa,source);
            auto& m=p.metadata();edir::save_profile(dest,m.profile,binary);
            std::cerr<<m.codec_count()<<" codec, "<<m.external_count()<<" external, "<<m.metadata_count()<<" metadata forms\n";return 0;
#else
            throw std::runtime_error("source adapters not built");
#endif
        }
        ged::Runtime runtime(limits);auto src=get();std::string name;
        if(src.starts_with("ref:")){auto p=edir::reference_profile(src.substr(4));name=p.name;runtime.install(std::move(p));}
        else {runtime.load(src);name=runtime.profiles().front();}
        auto s=runtime.open(name,c);
        if(cmd=="inspect"){std::cout<<edir::to_json(s.profile(),true)<<'\n';}
        else if(cmd=="forms"){for(auto& f:s.profile().forms)std::cout<<f.id<<' '<<f.mnemonic<<' '<<(edir::active(f,s.context())?"active":"inactive")<<' '<<int(f.availability)<<'\n';}
        else if(cmd=="encode"||cmd=="mnemonic"){
            auto id=get();std::vector<uint64_t> v;while(i<argc)v.push_back(number(get()));
            encoded(cmd=="encode"?s.encode(id,v):s.encode_mnemonic(id,v));
        }else if(cmd=="decode"){decoded(s.decode(unhex(get())));}
        else if(cmd=="reencode"){
            auto bytes=unhex(get());auto d=s.decode(bytes);auto mode=get();if(mode!="exact"&&mode!="canonical")throw std::invalid_argument("bad reencode mode");
            if(!d||!d.lookahead.empty()||d.consumed!=bytes.size())throw std::invalid_argument("not a standalone instruction");
            encoded(mode=="exact"?s.exact(d):s.canonical(d));
        }else if(cmd=="relocate"){
            auto id=get();auto address=number(get());std::vector<edir::Binding> bindings;edir::SymbolTable symbols;
            while(i<argc&&std::string_view(argv[i])!="--"){auto v=get();if(v.starts_with('@'))bindings.emplace_back(edir::Symbol{std::string(v.substr(1)),0});else bindings.emplace_back(number(v));}
            if(i<argc)++i;
            while(i<argc){auto v=get();auto eq=v.find('=');if(eq==v.npos||eq==0||!symbols.emplace(std::string(v.substr(0,eq)),number(v.substr(eq+1))).second)throw std::invalid_argument("bad/duplicate symbol");}
            auto artifact=s.encode_symbolic(id,bindings);if(!artifact)throw std::runtime_error(artifact.message);
            encoded(s.relocate(artifact,bindings,address,[&](std::string_view key)->std::optional<uint64_t>{auto it=symbols.find(key);return it==symbols.end()?std::nullopt:std::optional<uint64_t>(it->second);}));
        }else if(cmd=="stream"){
            auto path=get();auto offset=i<argc?number(get()):0;std::ifstream in(std::string(path),std::ios::binary);if(!in)throw std::runtime_error("cannot open stream");
            auto d=s.decoder(offset);uint8_t buf[4096];
            for(;;){
                in.read(reinterpret_cast<char*>(buf),sizeof buf);auto n=in.gcount();
                if(in.bad()||(!in.eof()&&in.fail()))throw std::runtime_error("stream read failed");
                if(d->feed({buf,size_t(n)})!=ged::Status::ok)throw std::runtime_error("stream buffer limit");
                if(in.eof())d->finish();
                for(;;){auto p=d->peek();if(p.end_of_stream())return 0;
                    if(p.truncated())throw std::runtime_error("truncated stream at "+std::to_string(p.offset()));
                    if(p.result().status==ged::Status::need_more)break;
                    std::cout<<p.offset()<<": ";decoded(p.result());
                    if(d->consume(p)!=ged::Status::ok)throw std::runtime_error("stream consume failed");
                }
            }
        }else throw std::invalid_argument("unknown command");
        if(i!=argc)throw std::invalid_argument("unexpected argument");
        return 0;
    }catch(const std::exception& e){std::cerr<<"ged: "<<e.what()<<'\n';usage();return 1;}
}
