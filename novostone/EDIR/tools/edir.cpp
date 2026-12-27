#include <edir/codec.hpp>
#include <edir/serialization.hpp>
#include <edir/profile.hpp>
#include <edir/relocation.hpp>
#include <edir/stream.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <system_error>
#ifdef _WIN32
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#endif

namespace {
constexpr std::size_t stream_limit=64u<<20;
struct Usage : std::runtime_error {using std::runtime_error::runtime_error;};
void help(std::ostream& out) {
    out << "Usage:\n"
           "  edir check PROFILE [context options]\n"
           "  edir dump PROFILE [--pretty]\n"
           "  edir convert PROFILE OUTPUT --to json|binary\n"
           "  edir derive BASE OVERLAY OUTPUT [--to json|binary] [--pretty]\n"
           "  edir encode PROFILE FORM OPERAND... [--mnemonic|--symbolic] [context options]\n"
           "  edir relocate PROFILE FORM OPERAND... --address N [--define NAME=ADDRESS]... [context options]\n"
           "  edir decode PROFILE HEX|PATH [--file] [context options]\n"
           "  edir stream PROFILE HEX|PATH [--file] [context options]\n"
           "  edir reencode PROFILE HEX|PATH [--canonical] [--file] [context options]\n"
           "\n"
           "PROFILE is JSON, EDIR binary container, or '-' for stdin.\n"
           "With --file, decode/stream/reencode read raw bytes (PATH '-' reads stdin).\n"
           "Context options: --mode NAME, --feature NAME (repeatable), --no-default-features.\n"
           "Operands: decimal/0x hexadecimal; negative signed values are sign-extended.\n"
           "With --symbolic an operand may be @symbol or @symbol:signed-addend.\n"
           "Encode/reencode print hexadecimal bytes; decode/stream print JSON lines.\n"
           "Symbolic encoding prints JSON including fixup metadata.\n"
           "Relocate resolves symbolic operands using explicit absolute addresses.\n"
           "Reencode preserves bytes by default; --canonical emits the same form without padding.\n";
}
struct Args {
    std::string command,profile,to;
    edir::Context context;
    bool file=false,pretty=false,mnemonic=false,symbolic=false,context_option=false,canonical=false;
    std::string address;
    std::vector<std::string> definitions;
    std::vector<std::string> positional;
};
Args parse(int argc,char** argv) {
    if(argc<3)throw Usage("command and profile required");
    Args a;a.command=argv[1];a.profile=argv[2];bool positional=false;
    auto value=[&](int& i){if(++i>=argc)throw Usage("missing option value");return std::string(argv[i]);};
    for(int i=3;i<argc;++i) {
        std::string v=argv[i];
        if(!positional&&v=="--"){positional=true;continue;}
        if(!positional&&v=="--mode"){if(!a.context.mode.empty())throw Usage("duplicate --mode");a.context.mode=value(i);if(a.context.mode.empty())throw Usage("empty mode");a.context_option=true;}
        else if(!positional&&v=="--feature"){auto f=value(i);if(f.empty())throw Usage("empty feature");a.context.features.push_back(std::move(f));a.context_option=true;}
        else if(!positional&&v=="--no-default-features"){a.context.use_defaults=false;a.context_option=true;}
        else if(!positional&&v=="--to"){if(!a.to.empty())throw Usage("duplicate --to");a.to=value(i);if(a.to.empty())throw Usage("empty output format");}
        else if(!positional&&v=="--file")a.file=true;
        else if(!positional&&v=="--pretty")a.pretty=true;
        else if(!positional&&v=="--mnemonic")a.mnemonic=true;
        else if(!positional&&v=="--symbolic")a.symbolic=true;
        else if(!positional&&v=="--canonical")a.canonical=true;
        else if(!positional&&v=="--address"){if(!a.address.empty())throw Usage("duplicate --address");a.address=value(i);if(a.address.empty())throw Usage("empty address");}
        else if(!positional&&v=="--define"){auto d=value(i);if(d.empty())throw Usage("empty definition");a.definitions.push_back(std::move(d));}
        else if(!positional&&v.starts_with("--"))throw Usage("unknown option: "+v);
        else a.positional.push_back(std::move(v));
    }
    const bool check=a.command=="check",dump=a.command=="dump",convert=a.command=="convert",derive=a.command=="derive",encoding=a.command=="encode";
    const bool decode=a.command=="decode"||a.command=="stream"||a.command=="reencode";
    const bool relocate=a.command=="relocate";
    if(!(check||dump||convert||derive||encoding||decode||relocate))throw Usage("unknown command: "+a.command);
    if((check||dump)&&!a.positional.empty())throw Usage("unexpected positional argument");
    if((convert||decode)&&a.positional.size()!=1)throw Usage("exactly one output or input argument is required");
    if(derive&&a.positional.size()!=2)throw Usage("derive requires an overlay and output path");
    if((encoding||relocate)&&a.positional.empty())throw Usage("missing form or mnemonic");
    if(!a.to.empty()&&!convert&&!derive)throw Usage("--to only applies to convert or derive");
    if(derive&&a.to.empty())a.to="json";
    if((convert||derive)&&a.to!="json"&&a.to!="binary")throw Usage("--to must specify json or binary");
    if(a.file&&!decode)throw Usage("--file only applies to decode, stream or reencode");
    if(a.pretty&&!dump&&!convert&&!derive)throw Usage("--pretty only applies to dump/convert/derive");
    if((convert||derive)&&a.pretty&&a.to=="binary")throw Usage("--pretty requires JSON output");
    if((a.mnemonic||a.symbolic)&&!encoding)throw Usage("encoding options only apply to encode");
    if(a.canonical&&a.command!="reencode")throw Usage("--canonical applies only to reencode");
    if(relocate&&a.address.empty())throw Usage("relocate requires an instruction --address");
    if(!relocate&&(!a.address.empty()||!a.definitions.empty()))throw Usage("address/definitions apply only to relocate");
    if(a.mnemonic&&a.symbolic)throw Usage("symbolic encoding requires an explicit form ID");
    if((dump||convert||derive)&&a.context_option)throw Usage("context options do not apply to serialization");
    if(a.profile=="-"&&(a.file||derive)&&a.positional[0]=="-")throw Usage("profile and input cannot both use stdin");
    return a;
}
edir::Bytes read_stream(std::istream& in,std::size_t limit) {
    edir::Bytes result;std::array<char,4096> buf{};
    while(in) {
        in.read(buf.data(),static_cast<std::streamsize>(buf.size()));
        auto n=in.gcount();
        if(n<0||static_cast<std::size_t>(n)>limit-result.size())throw std::runtime_error("input size limit exceeded");
        auto p=reinterpret_cast<const uint8_t*>(buf.data());result.insert(result.end(),p,p+n);
    }
    if(in.bad()||!in.eof())throw std::runtime_error("input read failure");
    return result;
}
edir::Bytes read_path(const std::string& path,std::size_t limit) {
    if(path=="-")return read_stream(std::cin,limit);
    std::ifstream in(path,std::ios::binary);
    if(!in)throw std::runtime_error("cannot open input: "+path);
    return read_stream(in,limit);
}
edir::Profile load(const std::string& path) {
    if(path!="-")return edir::load_profile(path);
    auto bytes=read_stream(std::cin,edir::SerializationLimits{}.max_bytes);
    constexpr char magic[]="EDIR\r\n\x1a\n";
    if(bytes.size()>=8&&!std::memcmp(bytes.data(),magic,8))return edir::from_binary(bytes);
    return edir::from_json(bytes.empty()?std::string_view{}:
        std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
}
uint64_t unsigned_number(std::string_view t) {
    int base=10;
    if(t.starts_with("0x")||t.starts_with("0X")){base=16;t.remove_prefix(2);}
    if(t.empty())throw Usage("invalid integer operand");
    uint64_t value=0;
    auto r=std::from_chars(t.data(),t.data()+t.size(),value,base);
    if(r.ec!=std::errc{}||r.ptr!=t.data()+t.size())throw Usage("invalid integer operand");
    return value;
}
uint64_t number(std::string_view t) {
    bool negative=t.starts_with("-");
    if(negative||t.starts_with("+"))t.remove_prefix(1);
    auto n=unsigned_number(t);
    if(negative) {
        if(n>(uint64_t{1}<<63))throw Usage("negative value outside int64");
        return uint64_t{0}-n;
    }
    return n;
}
int64_t signed_number(std::string_view t) {
    bool negative=t.starts_with("-");
    if(negative||t.starts_with("+"))t.remove_prefix(1);
    auto n=unsigned_number(t);
    if(negative) {
        if(n>(uint64_t{1}<<63))throw Usage("negative addend outside int64");
        if(n==(uint64_t{1}<<63))return std::numeric_limits<int64_t>::min();
        return -static_cast<int64_t>(n);
    }
    if(n>static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))throw Usage("addend outside int64");
    return static_cast<int64_t>(n);
}
edir::Binding binding(std::string_view t) {
    if(!t.starts_with("@"))return number(t);
    t.remove_prefix(1);auto i=t.find(':');
    auto name=t.substr(0,i);
    if(name.empty()||name.size()>1024)throw Usage("invalid symbol");
    return edir::Symbol{std::string(name),i==t.npos?0:signed_number(t.substr(i+1))};
}
int hex_digit(unsigned char c) noexcept {
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
edir::Bytes unhex(std::string_view s) {
    if(s.starts_with("0x")||s.starts_with("0X"))s.remove_prefix(2);
    edir::Bytes bytes;int high=-1;
    for(unsigned char c:s) {
        if(c==' '||c=='\t'||c=='\n'||c=='\r'||c==':'||c=='_') {
            if(high>=0)throw Usage("separator between hexadecimal nibbles");
            continue;
        }
        auto d=hex_digit(c);if(d<0)throw Usage("invalid hexadecimal input");
        if(high<0)high=d;
        else {
            if(bytes.size()>=stream_limit)throw Usage("byte input exceeds limit");
            bytes.push_back(static_cast<uint8_t>((high<<4)|d));high=-1;
        }
    }
    if(high>=0)throw Usage("odd number of hexadecimal digits");
    return bytes;
}
std::string hex(std::span<const uint8_t> bytes) {
    static constexpr char digits[]="0123456789abcdef";
    std::string s;s.reserve(bytes.size()*2);
    for(auto byte:bytes){s.push_back(digits[byte>>4]);s.push_back(digits[byte&15]);}
    return s;
}
std::string quote(std::string_view text) {
    static constexpr char digits[]="0123456789abcdef";
    std::string s; s.push_back('"');
    for(unsigned char c:text) {
        if(c=='"'||c=='\\'){s.push_back('\\');s.push_back(static_cast<char>(c));}
        else if(c<32){s+="\\u00";s.push_back(digits[c>>4]);s.push_back(digits[c&15]);}
        else s.push_back(static_cast<char>(c));
    }
    return s+'"';
}
void print_decoded(const edir::DecodeResult& r,size_t offset) {
    std::cout<<"{\"offset\":"<<offset<<",\"form_id\":"<<quote(r.form_id)
             <<",\"mnemonic\":"<<quote(r.mnemonic)<<",\"consumed\":"<<r.consumed
             <<",\"original\":"<<quote(hex(r.original))<<",\"lookahead\":"<<quote(hex(r.lookahead))<<",\"operands\":[";
    bool first=true;for(auto v:r.operands){if(!first)std::cout<<',';first=false;std::cout<<quote(std::to_string(v));}
    std::cout<<"]}\n";
}
void print_encoding(const edir::EncodeResult& r) {
    std::cout<<"{\"form_id\":"<<quote(r.form_id)<<",\"bytes\":"<<quote(hex(r.bytes))<<",\"fixups\":[";
    bool first=true;
    for(const auto& f:r.fixups) {
        if(!first)std::cout<<',';
        first=false;
        std::cout<<"{\"operand\":"<<quote(f.operand)<<",\"symbol\":"<<quote(f.symbol)<<",\"kind\":"<<quote(f.kind)
                 <<",\"addend\":"<<quote(std::to_string(f.addend))<<",\"pc_bias\":"<<quote(std::to_string(f.pc_bias))
                 <<",\"pc_relative\":"<<(f.pc_relative?"true":"false")
                 <<",\"use_instruction_end\":"<<(f.use_instruction_end?"true":"false")
                 <<",\"is_signed\":"<<(f.is_signed?"true":"false")<<",\"width\":"<<unsigned(f.width)
                 <<",\"scale\":"<<quote(std::to_string(f.scale))<<",\"slices\":[";
        bool slice_first=true;
        for(const auto& s:f.slices) {
            if(!slice_first)std::cout<<',';
            slice_first=false;
            std::cout<<"{\"wire_bit\":"<<s.wire_bit<<",\"width\":"<<unsigned(s.width)
                     <<",\"value_bit\":"<<unsigned(s.value_bit)<<'}';
        }
        std::cout<<"]}";
    }
    std::cout<<"]}\n";
}
int exit_status(edir::Status status) {
    switch(status){
        case edir::Status::ok:return 0;
        case edir::Status::bad_profile:return 3;
        case edir::Status::need_more:return 4;
        case edir::Status::invalid:return 5;
        case edir::Status::unsupported:return 6;
        case edir::Status::ambiguous:return 7;
        case edir::Status::reserved:return 8;
        case edir::Status::limit:return 9;
        case edir::Status::bad_operands:return 10;
        case edir::Status::not_found:return 11;
    }
    return 3;
}
int failure(edir::Status s,std::string_view message,std::size_t offset=0,std::size_t required=0) {
    std::cerr<<"edir: "<<edir::status_name(s)<<" at byte "<<offset;
    if(!message.empty())std::cerr<<": "<<message;
    if(required)std::cerr<<" (need at least "<<required<<" bytes)";
    std::cerr<<'\n';return exit_status(s);
}
int run(const Args& a) {
    auto p=load(a.profile);
    if(a.command=="check") {
        auto validation=edir::validate(p);
        for(const auto& d:validation.diagnostics)std::cerr<<(d.severity==edir::Diagnostic::Severity::error?"error":"warning")<<" ["<<d.code<<"] "<<d.subject<<": "<<d.message<<'\n';
        if(!validation.ok())return 3;
        if(a.context_option) {
            std::string e;
            if(!edir::resolve_context(p,a.context,&e))return failure(edir::Status::bad_profile,e);
        }
        std::cout<<"ok: "<<p.name<<" ("<<p.forms.size()<<" forms)\n";return 0;
    }
    if(a.command=="dump"){std::cout<<edir::to_json(p,a.pretty)<<'\n';return 0;}
    if(a.command=="convert"||a.command=="derive") {
        std::string destination=a.positional.back();
        if(a.command=="derive") {
            auto bytes=read_path(a.positional[0],edir::SerializationLimits{}.max_bytes);
            auto overlay=edir::overlay_from_json(bytes.empty()?std::string_view{}:
                std::string_view(reinterpret_cast<const char*>(bytes.data()),bytes.size()));
            p=edir::derive_profile(p,overlay);
        }
        auto binary=a.to=="binary";
        if(destination!="-") {
            if(!binary) {
                // Match stdout formatting exactly: compact by default,
                // pretty only when requested. Generate before opening.
                auto contents=edir::to_json(p,a.pretty)+'\n';
                std::ofstream out(destination,std::ios::binary|std::ios::trunc);
                if(!out)throw std::runtime_error("cannot open output");
                out.write(contents.data(),static_cast<std::streamsize>(contents.size()));
                out.close();
                if(!out)throw std::runtime_error("output write failure");
            } else edir::save_profile(destination,p,binary);
        } else if(binary) {
            auto bytes=edir::to_binary(p);
            std::cout.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        } else std::cout<<edir::to_json(p,a.pretty)<<'\n';
        return 0;
    }
    edir::Codec codec(std::move(p),a.context);
    if(a.command=="relocate") {
        edir::SymbolTable table;
        for(const auto& def:a.definitions) {
            auto pos=def.find('=');
            if(!pos||pos==def.npos||pos+1==def.size())throw Usage("symbol definition must be NAME=ADDRESS");
            auto address=unsigned_number(std::string_view(def).substr(pos+1));
            if(!table.emplace(def.substr(0,pos),address).second)throw Usage("duplicate symbol definition");
        }
        std::vector<edir::Binding> values;
        for(std::size_t i=1;i<a.positional.size();++i)values.push_back(binding(a.positional[i]));
        auto encoded=codec.encode_symbolic(a.positional.front(),values);
        if(!encoded)return failure(encoded.status,encoded.message);
        auto resolved=edir::resolve_fixups(codec,encoded,values,unsigned_number(a.address),table);
        if(!resolved)return failure(resolved.status,resolved.message);
        std::cout<<hex(resolved.bytes)<<'\n';return 0;
    }
    if(a.command=="encode") {
        const auto& id=a.positional.front();
        if(a.symbolic) {
            std::vector<edir::Binding> values;
            for(std::size_t i=1;i<a.positional.size();++i)values.push_back(binding(a.positional[i]));
            auto encoded=codec.encode_symbolic(id,values);
            if(!encoded)return failure(encoded.status,encoded.message);
            print_encoding(encoded);return 0;
        }
        std::vector<uint64_t> values;
        for(std::size_t i=1;i<a.positional.size();++i)values.push_back(number(a.positional[i]));
        auto encoded=a.mnemonic?codec.encode_mnemonic(id,values):codec.encode(id,values);
        if(!encoded)return failure(encoded.status,encoded.message);
        std::cout<<hex(encoded.bytes)<<'\n';return 0;
    }
    if(a.command=="stream") {
        constexpr std::size_t chunk_size=4096;
        edir::StreamDecoder stream(codec,chunk_size+codec.profile().max_bytes);
        auto drain=[&] {
            while(true) {
                auto p=stream.peek();
                if(p.end_of_stream())return 0;
                const auto& d=p.result();
                if(d.status==edir::Status::need_more&&!stream.finished())return 0;
                if(!d)return failure(d.status,d.message,p.offset(),d.required);
                auto consumed=stream.consume(p);
                if(consumed!=edir::Status::ok)return failure(consumed,"decoder could not consume observation",p.offset());
                print_decoded(d,p.offset());
            }
        };
        auto feed=[&](std::span<const uint8_t> in) {
            auto s=stream.feed(in);
            if(s!=edir::Status::ok)return failure(s,"decoder feed failed",stream.offset());
            return drain();
        };
        if(a.file) {
            std::ifstream file;
            std::istream* in=&std::cin;
            const auto& path=a.positional[0];
            if(path!="-"){
                file.open(path,std::ios::binary);
                if(!file)throw std::runtime_error("cannot open input: "+path);
                in=&file;
            }
            std::array<char,chunk_size> buf{};
            std::size_t total=0;
            while(*in) {
                in->read(buf.data(),static_cast<std::streamsize>(buf.size()));
                auto n=static_cast<std::size_t>(in->gcount());
                if(n>stream_limit-total)return failure(edir::Status::limit,"input size limit exceeded",total);
                total+=n;
                if(n)if(auto rc=feed({reinterpret_cast<const uint8_t*>(buf.data()),n});rc)return rc;
            }
            if(in->bad()||!in->eof())throw std::runtime_error("input read failure");
        } else {
            auto bytes=unhex(a.positional[0]);
            for(std::size_t i=0;i<bytes.size();) {
                auto n=std::min(chunk_size,bytes.size()-i);
                if(auto rc=feed(std::span<const uint8_t>(bytes).subspan(i,n));rc)return rc;
                i+=n;
            }
        }
        stream.finish();
        return drain();
    }
    auto bytes=a.file?read_path(a.positional[0],stream_limit):unhex(a.positional[0]);
    auto d=codec.decode(bytes);
    if(!d)return failure(d.status,d.message,0,d.required);
    if(a.command=="reencode") {
        if(d.consumed>bytes.size()||d.lookahead.size()!=bytes.size()-d.consumed)
            return failure(edir::Status::invalid,"trailing input; reencode accepts only one instruction and required lookahead",d.consumed);
        auto r=codec.encode_exact(d);
        if(!r)return failure(r.status,r.message);
        if(a.canonical) {
            r=codec.encode(d.form_id,d.operands);
            if(!r)return failure(r.status,r.message);
        }
        std::cout<<hex(r.bytes)<<'\n';return 0;
    }
    print_decoded(d,0);return 0;
}
} // namespace
int main(int argc,char** argv) {
    try {
#ifdef _WIN32
        // Text translation would corrupt raw instruction bytes and EDIR magic.
        if(_setmode(_fileno(stdin),_O_BINARY)<0||_setmode(_fileno(stdout),_O_BINARY)<0)
            throw std::runtime_error("cannot switch standard streams to binary mode");
#endif
        if(argc==2&&(std::string_view(argv[1])=="--help"||std::string_view(argv[1])=="-h")){help(std::cout);return 0;}
        if(argc==2&&std::string_view(argv[1])=="--version"){std::cout<<"EDIR schema "<<edir::schema_version<<'\n';return 0;}
        auto result=run(parse(argc,argv));
        if(!std::cout.flush()){std::cerr<<"edir: output write failure\n";return 3;}
        return result;
    } catch(const Usage& e) {std::cerr<<"edir: "<<e.what()<<'\n';help(std::cerr);return 2;}
      catch(const std::exception& e){std::cerr<<"edir: "<<e.what()<<'\n';return 3;}
}
