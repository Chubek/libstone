#include <ged/GED.hpp>
#ifdef GED_HAVE_ADAPTERS
#include <ged/adapters.hpp>
#endif
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

namespace {
class UsageError : public std::invalid_argument {
public:
    using std::invalid_argument::invalid_argument;
};

std::uint64_t unsigned_number(std::string_view text, std::string_view label) {
    int base = 10;
    if (text.starts_with("0x") || text.starts_with("0X")) {
        text.remove_prefix(2);
        base = 16;
    }
    std::uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
    if (error != std::errc{} || end != text.data() + text.size())
        throw UsageError("invalid " + std::string(label));
    return value;
}

std::uint64_t operand_number(std::string_view text) {
    const bool negative = text.starts_with('-');
    if (negative || text.starts_with('+'))
        text.remove_prefix(1);
    const auto value = unsigned_number(text, "integer operand");
    if (negative && value > (std::uint64_t{1} << 63))
        throw UsageError("negative operand outside int64");
    return negative ? std::uint64_t{0} - value : value;
}
ged::Bytes unhex(std::string_view s){
    if(s.size()%2)throw UsageError("odd hex length");
    ged::Bytes v;for(size_t i=0;i<s.size();i+=2){unsigned x=0;auto [p,e]=std::from_chars(s.data()+i,s.data()+i+2,x,16);if(e!=std::errc{}||p!=s.data()+i+2)throw UsageError("bad hex");v.push_back(uint8_t(x));}return v;
}
void hex(const ged::Bytes& v){for(auto b:v)std::cout<<std::hex<<std::setfill('0')<<std::setw(2)<<unsigned(b);std::cout<<std::dec<<'\n';}
std::string status_message(ged::Status status, std::string_view message) {
    return std::string(edir::status_name(status)) + ": " + std::string(message);
}
void decoded(const ged::DecodeResult& r, std::optional<std::uint64_t> offset = {}){
    if(!r) {
        auto message = status_message(r.status, r.message);
        if (offset)
            message = "stream at " + std::to_string(*offset) + ": " + message;
        throw std::runtime_error(message);
    }
    if (offset)
        std::cout << *offset << ": ";
    std::cout<<r.form_id;for(auto v:r.operands)std::cout<<' '<<v;std::cout<<" ["<<r.consumed<<"]\n";
}
void encoded(const ged::EncodeResult& r){
    if(!r)throw std::runtime_error(status_message(r.status, r.message));
    if(!r.fixups.empty())throw std::runtime_error("unresolved fixups");
    hex(r.bytes);
}

void stream(std::istream& input, const ged::Session& session, std::uint64_t offset) {
    auto decoder = session.decoder(offset);
    std::uint8_t buffer[4096];
    for (;;) {
        const auto room = decoder->max_buffer() - decoder->buffered();
        if (room == 0)
            throw std::runtime_error("stream buffer exhausted at " + std::to_string(decoder->offset()));
        input.read(reinterpret_cast<char*>(buffer), std::min(sizeof buffer, room));
        if (input.bad() || (input.fail() && !input.eof()))
            throw std::runtime_error("stream read failed");
        const auto status = decoder->feed({buffer, static_cast<std::size_t>(input.gcount())});
        if (status != ged::Status::ok)
            throw std::runtime_error(status_message(status, "cannot feed stream at " +
                std::to_string(decoder->offset()) + " (buffer or offset limit)"));
        if (input.eof())
            decoder->finish();

        for (;;) {
            const auto next = decoder->peek();
            if (next.end_of_stream())
                return;
            if (next.truncated())
                throw std::runtime_error("truncated stream at " + std::to_string(next.offset()));
            if (next.result().status == ged::Status::need_more)
                break;
            decoded(next.result(), next.offset());
            const auto consumed = decoder->consume(next);
            if (consumed != ged::Status::ok)
                throw std::runtime_error(status_message(consumed, "stream consume failed"));
        }
    }
}

void usage(std::ostream& out){
    out<<"ged [--mode MODE] [--feature FEATURE] [--no-defaults] [--cache N] [--byte-table] COMMAND ...\n"
      "  PROFILE: EDIR JSON/binary file or ref:rv64-mini (see references)\n"
      "  references | inspect PROFILE | forms PROFILE\n"
      "  encode PROFILE FORM VALUE... | mnemonic PROFILE MNEMONIC VALUE...\n"
      "  decode PROFILE HEX | stream PROFILE FILE|- [OFFSET]\n"
      "  stream reads raw bytes; '-' selects stdin and OFFSET sets the initial address\n"
      "  reencode PROFILE HEX exact|canonical\n"
      "  relocate PROFILE FORM ADDRESS BINDING... -- SYMBOL=ADDRESS...\n"
      "  BINDING is integer or @SYMBOL (zero addend)\n"
      "  import archml|isa SOURCE OUTPUT.edir [--binary] (requires adapters)\n"
      "  -h, --help\n";
}
}
int main(int argc,char** argv){
    try{
        if (argc == 2 && (std::string_view(argv[1]) == "--help" || std::string_view(argv[1]) == "-h")) {
            usage(std::cout);
            return 0;
        }
        ged::Context c;ged::Limits limits;
        int i=1;auto get=[&]()->std::string_view{if(i>=argc)throw UsageError("missing argument");return argv[i++];};
        while(i<argc&&std::string_view(argv[i]).starts_with("--")){
            auto flag=get();if(flag=="--mode")c.mode=get();else if(flag=="--feature")c.features.emplace_back(get());
            else if(flag=="--no-defaults")c.use_defaults=false;
            else if(flag=="--cache"){
                const auto entries = unsigned_number(get(), "cache entry count");
                if (entries > std::numeric_limits<std::size_t>::max())
                    throw UsageError("cache entry count out of range");
                limits.decode_cache_entries = static_cast<std::size_t>(entries);
            }else if(flag=="--byte-table")limits.byte_table=true;
            else throw UsageError("unknown option: " + std::string(flag));
        }
        auto cmd=get();
        auto no_extra_args = [&] {
            if (i != argc)
                throw UsageError("unexpected argument: " + std::string(argv[i]));
        };
        if(cmd=="references"){
            no_extra_args();
            for(auto& n:edir::reference_profiles())std::cout<<n<<'\n';
            return 0;
        }
        if(cmd=="import"){
#ifdef GED_HAVE_ADAPTERS
            auto kind=get();auto source=get();auto dest=get();
            if(kind!="archml"&&kind!="isa")throw UsageError("bad import type");
            bool binary=false;if(i<argc){if(get()!="--binary")throw UsageError("unknown import option");binary=true;}
            no_extra_args();
            auto p=ged::ImportedProfile::load(kind=="archml"?ged::Source::archml:ged::Source::simple_isa,source);
            auto& m=p.metadata();edir::save_profile(dest,m.profile,binary);
            std::cerr<<m.codec_count()<<" codec, "<<m.external_count()<<" external, "<<m.metadata_count()<<" metadata forms\n";return 0;
#else
            throw std::runtime_error("source adapters not built");
#endif
        }
        if (cmd!="inspect" && cmd!="forms" && cmd!="encode" && cmd!="mnemonic" &&
            cmd!="decode" && cmd!="reencode" && cmd!="relocate" && cmd!="stream")
            throw UsageError("unknown command: " + std::string(cmd));

        ged::Runtime runtime(limits);auto src=get();std::string name;
        if(src.starts_with("ref:")){auto p=edir::reference_profile(src.substr(4));name=p.name;runtime.install(std::move(p));}
        else {runtime.load(src);name=runtime.profiles().front();}
        auto s=runtime.open(name,c);
        if(cmd=="inspect"){no_extra_args();std::cout<<edir::to_json(s.profile(),true)<<'\n';}
        else if(cmd=="forms"){no_extra_args();for(auto& f:s.profile().forms)std::cout<<f.id<<' '<<f.mnemonic<<' '<<(edir::active(f,s.context())?"active":"inactive")<<' '<<int(f.availability)<<'\n';}
        else if(cmd=="encode"||cmd=="mnemonic"){
            auto id=get();std::vector<uint64_t> v;while(i<argc)v.push_back(operand_number(get()));
            encoded(cmd=="encode"?s.encode(id,v):s.encode_mnemonic(id,v));
        }else if(cmd=="decode"){
            auto bytes=get();
            no_extra_args();
            decoded(s.decode(unhex(bytes)));
        }
        else if(cmd=="reencode"){
            auto input=get();auto mode=get();
            no_extra_args();
            if(mode!="exact"&&mode!="canonical")throw UsageError("bad reencode mode");
            auto bytes=unhex(input);auto d=s.decode(bytes);
            if(!d)throw std::runtime_error(status_message(d.status, d.message));
            if(!d.lookahead.empty()||d.consumed!=bytes.size())throw std::runtime_error("not a standalone instruction");
            encoded(mode=="exact"?s.exact(d):s.canonical(d));
        }else if(cmd=="relocate"){
            auto id=get();auto address=unsigned_number(get(), "instruction address");std::vector<edir::Binding> bindings;edir::SymbolTable symbols;
            while(i<argc&&std::string_view(argv[i])!="--"){
                auto v=get();
                if(v.starts_with('@')){
                    if(v.size()==1)throw UsageError("empty symbol binding");
                    bindings.emplace_back(edir::Symbol{std::string(v.substr(1)),0});
                }else bindings.emplace_back(operand_number(v));
            }
            if(i<argc)++i;
            while(i<argc){
                auto v=get();auto eq=v.find('=');
                if(eq==v.npos||eq==0)throw UsageError("expected SYMBOL=ADDRESS");
                auto target=unsigned_number(v.substr(eq+1), "symbol address");
                if(!symbols.emplace(std::string(v.substr(0,eq)),target).second)
                    throw UsageError("duplicate symbol: " + std::string(v.substr(0,eq)));
            }
            auto artifact=s.encode_symbolic(id,bindings);
            if(!artifact)throw std::runtime_error(status_message(artifact.status, artifact.message));
            encoded(s.relocate(artifact,bindings,address,[&](std::string_view key)->std::optional<uint64_t>{auto it=symbols.find(key);return it==symbols.end()?std::nullopt:std::optional<uint64_t>(it->second);}));
        }else if(cmd=="stream"){
            auto path=get();
            auto offset=i<argc?unsigned_number(get(), "stream offset"):0;
            no_extra_args();
            if(path=="-"){
#ifdef _WIN32
                if (_setmode(_fileno(stdin), _O_BINARY) == -1)
                    throw std::runtime_error("cannot set stdin to binary mode");
#endif
                stream(std::cin, s, offset);
            }else{
                std::ifstream in(std::string(path),std::ios::binary);
                if(!in)throw std::runtime_error("cannot open stream: " + std::string(path));
                stream(in, s, offset);
            }
        }
        return 0;
    }catch(const UsageError& e){
        std::cerr<<"ged: "<<e.what()<<'\n';
        usage(std::cerr);
    }catch(const std::exception& e){
        std::cerr<<"ged: "<<e.what()<<'\n';
    }
    return 1;
}
