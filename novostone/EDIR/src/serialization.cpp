#include <edir/serialization.hpp>
#include <edir/profile.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <limits>
#include <set>
#include <type_traits>
#include <utility>

namespace edir {
namespace {
using J=nlohmann::json;
constexpr std::size_t hard_bytes=64u<<20, hard_depth=256, hard_nodes=2000000;
constexpr std::size_t binary_header=24;
constexpr std::array<std::uint8_t,8> magic={'E','D','I','R','\r','\n',0x1a,'\n'};
[[noreturn]] void error(std::string_view path,std::string_view msg) {
    throw SerializationError(std::string(path)+": "+std::string(msg));
}
std::string path_of(std::string_view p,std::string_view k) {
    return std::string(p)+"."+std::string(k);
}
std::string index_path(std::string_view p,std::size_t i) {
    return std::string(p)+"["+std::to_string(i)+"]";
}
void check_limits(const SerializationLimits& l) {
    if(!l.max_bytes||l.max_bytes>hard_bytes||!l.max_depth||l.max_depth>hard_depth||
       !l.max_nodes||l.max_nodes>hard_nodes)error("limits","outside supported nonzero ceilings");
}
J parse(std::string_view src,SerializationLimits l) {
    check_limits(l);
    if(src.size()>l.max_bytes)error("json","input byte limit exceeded");
    // A raw NUL cannot legally occur in a JSON document. Explicitly reject
    // it so a tokenizer that treats NUL as EOF cannot ignore trailing data.
    if(src.find('\0')!=src.npos)error("json","raw NUL byte");
    std::vector<std::set<std::string,std::less<>>> objects;
    std::size_t nodes=0;
    try {
        return J::parse(src.begin(),src.end(),
            [&](int d,J::parse_event_t event,J& v) {
                if(d<0||std::size_t(d)>l.max_depth)error("json","nesting depth limit exceeded");
                if(++nodes>l.max_nodes)error("json","node limit exceeded");
                switch(event) {
                case J::parse_event_t::object_start: objects.emplace_back();break;
                case J::parse_event_t::key:
                    if(objects.empty())error("json","unexpected object key");
                    if(!objects.back().insert(v.get<std::string>()).second)
                        error("json","duplicate object key");
                    break;
                case J::parse_event_t::object_end:
                    if(objects.empty())error("json","unexpected object end");
                    objects.pop_back();break;
                default:break;
                }
                return true;
            },true,false); // strict JSON; comments not accepted
    } catch(const SerializationError&) {throw;}
      catch(const J::exception& e){error("json",e.what());}
}
std::string text(const J& v,std::string_view p) {
    if(!v.is_string())error(p,"expected string");
    const auto& s=v.get_ref<const std::string&>();
    if(s.size()>65536)error(p,"string length limit exceeded");
    if(s.find('\0')!=s.npos)error(p,"NUL not allowed in text");
    return s;
}
void keys(const J& j,std::string_view p,std::initializer_list<std::string_view> allowed) {
    if(!j.is_object())error(p,"expected object");
    for(auto i=j.begin();i!=j.end();++i)
        if(std::find(allowed.begin(),allowed.end(),i.key())==allowed.end())
            error(path_of(p,i.key()),"unknown field");
}
const J& required(const J& j,std::string_view p,const char* key) {
    auto i=j.find(key);
    if(i==j.end())error(path_of(p,key),"missing field");
    return *i;
}
bool flag(const J& j,std::string_view p) {
    if(!j.is_boolean())error(p,"expected Boolean");
    return j.get<bool>();
}
template<class T> T integer_string(const std::string& s,std::string_view p) {
    // Decimal integer spelling is unambiguous. No '+', leading zeros, or
    // negative zero. Unsigned fields reject minus including '-0'.
    if(s.empty() || s[0]=='+' || (s.size()>1&&s[0]=='0') ||
       (s[0]=='-'&&(s.size()<2||s[1]=='0'||std::is_unsigned_v<T>)))
        error(p,"invalid decimal integer spelling");
    T out{};
    auto [e,ec]=std::from_chars(s.data(),s.data()+s.size(),out,10);
    if(ec!=std::errc{}||e!=s.data()+s.size())error(p,"invalid or overflowing decimal integer");
    return out;
}
std::uint64_t unsigned_number(const J& j,std::string_view p) {
    if(j.is_string())return integer_string<std::uint64_t>(text(j,p),p);
    // The parser represents nonnegative integer tokens as unsigned.
    // A signed zero here came from the negative token "-0".
    if(j.is_number_unsigned())return j.get<std::uint64_t>();
    error(p,"expected exact unsigned integer");
}
std::int64_t signed_number(const J& j,std::string_view p) {
    if(j.is_string())return integer_string<std::int64_t>(text(j,p),p);
    if(j.is_number_unsigned()) {
        auto n=j.get<std::uint64_t>();
        if(n<=std::uint64_t(std::numeric_limits<std::int64_t>::max()))return static_cast<std::int64_t>(n);
    } else if(j.is_number_integer())return j.get<std::int64_t>();
    error(p,"expected exact signed integer");
}
template<class T> T small_unsigned(const J& j,std::string_view p) {
    auto n=unsigned_number(j,p);
    if(n>std::numeric_limits<T>::max())error(p,"unsigned integer outside field width");
    return static_cast<T>(n);
}
template<class T> T small_signed(const J& j,std::string_view p) {
    auto n=signed_number(j,p);
    if(n<std::numeric_limits<T>::min()||n>std::numeric_limits<T>::max())
        error(p,"signed integer outside field width");
    return static_cast<T>(n);
}
template<class T,class F> std::vector<T> array(const J& j,std::string_view p,F convert) {
    if(!j.is_array())error(p,"expected array");
    std::vector<T> out;out.reserve(j.size());
    std::size_t i=0;
    for(const auto& item:j)out.push_back(convert(item,index_path(p,i++)));
    return out;
}
template<class T,class F> std::vector<T> array_or(const J& j,std::string_view p,const char* key,F f) {
    auto i=j.find(key);
    return i==j.end()?std::vector<T>{}:array<T>(*i,path_of(p,key),f);
}
template<class T,class F> T value_or(const J& j,std::string_view p,const char* key,T fallback,F f) {
    auto i=j.find(key);
    return i==j.end()?std::move(fallback):f(*i,path_of(p,key));
}
template<class T,class F> std::optional<T> optional_value(const J& j,std::string_view p,const char* key,F f) {
    auto i=j.find(key);
    if(i==j.end())return std::nullopt;
    return f(*i,path_of(p,key));
}
template<class T,class F> J write_array(const std::vector<T>& src,F f) {
    J result=J::array();
    for(const auto& x:src)result.push_back(f(x));
    return result;
}
J wide(std::uint64_t x){return J(std::to_string(x));}
J wide_signed(std::int64_t x){return J(std::to_string(x));}
template<class T> T string_enum(const J& j,std::string_view p,
                                 std::initializer_list<std::pair<std::string_view,T>> choices) {
    auto s=text(j,p);
    for(const auto& [n,v]:choices)if(s==n)return v;
    error(p,"unknown enum value");
}
ByteOrder byte_order(const J& j,std::string_view p) {
    return string_enum<ByteOrder>(j,p,{{"little",ByteOrder::little},{"big",ByteOrder::big}});
}
const char* byte_order_name(ByteOrder v) {
    switch(v){case ByteOrder::little:return "little";case ByteOrder::big:return "big";}
    error("byte_order","unknown enum value");
}
OperandKind operand_kind(const J& j,std::string_view p) {
    return string_enum<OperandKind>(j,p,{{"reg",OperandKind::reg},{"immediate",OperandKind::immediate},
        {"relative",OperandKind::relative},{"memory_component",OperandKind::memory_component},
        {"selector",OperandKind::selector}});
}
const char* kind_name(OperandKind v) {
    switch(v){case OperandKind::reg:return "reg";case OperandKind::immediate:return "immediate";
    case OperandKind::relative:return "relative";case OperandKind::memory_component:return "memory_component";
    case OperandKind::selector:return "selector";}
    error("operand.kind","unknown enum value");
}
OperandEncoding operand_encoding(const J& j,std::string_view p) {
    return string_enum<OperandEncoding>(j,p,{{"bits",OperandEncoding::bits},
       {"uleb",OperandEncoding::uleb},{"sleb",OperandEncoding::sleb}});
}
const char* encoding_name(OperandEncoding v) {
    switch(v){case OperandEncoding::bits:return "bits";case OperandEncoding::uleb:return "uleb";
        case OperandEncoding::sleb:return "sleb";}
    error("operand.encoding","unknown enum value");
}
Availability availability(const J& j,std::string_view p) {
    return string_enum<Availability>(j,p,{{"codec",Availability::codec},{"external",Availability::external},
        {"metadata_only",Availability::metadata_only}});
}
const char* availability_name(Availability v) {
    switch(v){case Availability::codec:return "codec";case Availability::external:return "external";
        case Availability::metadata_only:return "metadata_only";}
    error("form.availability","unknown enum value");
}
std::string hex(const Bytes& b) {
    constexpr char digits[]="0123456789abcdef";
    std::string s;s.reserve(b.size()*2);
    for(auto x:b){s+=digits[x>>4];s+=digits[x&15];}
    return s;
}
unsigned nibble(char c,std::string_view p) {
    if(c>='0'&&c<='9')return unsigned(c-'0');
    if(c>='a'&&c<='f')return unsigned(c-'a'+10);
    if(c>='A'&&c<='F')return unsigned(c-'A'+10);
    error(p,"invalid hexadecimal digit");
}
Bytes bytes(const J& j,std::string_view p) {
    auto s=text(j,p);
    if(s.size()%2||s.size()/2>max_instruction_bytes)error(p,"invalid hex byte string length");
    Bytes out;out.reserve(s.size()/2);
    for(std::size_t i=0;i<s.size();i+=2)
        out.push_back(static_cast<std::uint8_t>((nibble(s[i],p)<<4)|nibble(s[i+1],p)));
    return out;
}

Slice read_slice(const J& j,std::string_view p) {
    keys(j,p,{"wire_bit","width","value_bit"});
    return {small_unsigned<std::uint16_t>(required(j,p,"wire_bit"),path_of(p,"wire_bit")),
      small_unsigned<std::uint8_t>(required(j,p,"width"),path_of(p,"width")),
      small_unsigned<std::uint8_t>(required(j,p,"value_bit"),path_of(p,"value_bit"))};
}
J write_slice(const Slice& v) {
    return {{"wire_bit",v.wire_bit},{"width",v.width},{"value_bit",v.value_bit}};
}
Feature read_feature(const J& j,std::string_view p) {
    keys(j,p,{"name","implies","conflicts"});
    return {text(required(j,p,"name"),path_of(p,"name")),
        array_or<std::string>(j,p,"implies",text),array_or<std::string>(j,p,"conflicts",text)};
}
J write_feature(const Feature& v){return {{"name",v.name},{"implies",v.implies},{"conflicts",v.conflicts}};}
Register read_register(const J& j,std::string_view p) {
    keys(j,p,{"name","bank","encoding","bits","aliases"});
    return {text(required(j,p,"name"),path_of(p,"name")),text(required(j,p,"bank"),path_of(p,"bank")),
        unsigned_number(required(j,p,"encoding"),path_of(p,"encoding")),
        small_unsigned<std::uint16_t>(required(j,p,"bits"),path_of(p,"bits")),
        array_or<std::string>(j,p,"aliases",text)};
}
J write_register(const Register& v) {
    return {{"name",v.name},{"bank",v.bank},{"encoding",wide(v.encoding)},{"bits",v.bits},{"aliases",v.aliases}};
}
RegisterKey read_register_key(const J& j,std::string_view p) {
    keys(j,p,{"bank","name"});
    return {text(required(j,p,"bank"),path_of(p,"bank")),text(required(j,p,"name"),path_of(p,"name"))};
}
J write_register_key(const RegisterKey& v){return {{"bank",v.bank},{"name",v.name}};}
Relocation read_relocation(const J& j,std::string_view p) {
    keys(j,p,{"kind","pc_relative","use_instruction_end","pc_bias"});
    return {text(required(j,p,"kind"),path_of(p,"kind")),
        value_or(j,p,"pc_relative",false,flag),value_or(j,p,"use_instruction_end",false,flag),
        value_or(j,p,"pc_bias",std::int64_t{0},signed_number)};
}
J write_relocation(const Relocation& v) {
    return {{"kind",v.kind},{"pc_relative",v.pc_relative},{"use_instruction_end",v.use_instruction_end},
        {"pc_bias",wide_signed(v.pc_bias)}};
}
Operand read_operand(const J& j,std::string_view p) {
    keys(j,p,{"name","kind","encoding","width","is_signed","scale","slices","constant",
        "allowed","excluded","register_bank","relocation","leb_policy"});
    Operand o;
    o.name=text(required(j,p,"name"),path_of(p,"name"));
    o.kind=value_or(j,p,"kind",o.kind,operand_kind);
    o.encoding=value_or(j,p,"encoding",o.encoding,operand_encoding);
    if(j.contains("leb_policy"))
        o.leb_policy=string_enum<LebPolicy>(j.at("leb_policy"),path_of(p,"leb_policy"),
                    {{"canonical",LebPolicy::canonical},{"padded",LebPolicy::padded}});
    o.width=small_unsigned<std::uint8_t>(required(j,p,"width"),path_of(p,"width"));
    o.is_signed=value_or(j,p,"is_signed",o.is_signed,flag);
    o.scale=value_or(j,p,"scale",o.scale,unsigned_number);
    o.slices=array_or<Slice>(j,p,"slices",read_slice);
    if(j.contains("constant")&&!j.at("constant").is_null())
        o.constant=unsigned_number(j.at("constant"),path_of(p,"constant"));
    o.allowed=array_or<std::uint64_t>(j,p,"allowed",unsigned_number);
    o.excluded=array_or<std::uint64_t>(j,p,"excluded",unsigned_number);
    o.register_bank=value_or(j,p,"register_bank",std::string{},text);
    if(j.contains("relocation")&&!j.at("relocation").is_null())
        o.relocation=read_relocation(j.at("relocation"),path_of(p,"relocation"));
    return o;
}
J write_operand(const Operand& o) {
    J j= {{"name",o.name},{"kind",kind_name(o.kind)},{"encoding",encoding_name(o.encoding)},
        {"width",o.width},{"is_signed",o.is_signed},{"scale",wide(o.scale)},
        {"slices",write_array(o.slices,write_slice)},{"constant",o.constant?wide(*o.constant):J(nullptr)},
        {"allowed",write_array(o.allowed,wide)},{"excluded",write_array(o.excluded,wide)},
        {"register_bank",o.register_bank},{"relocation",o.relocation?write_relocation(*o.relocation):J(nullptr)}};
    if(o.leb_policy==LebPolicy::padded)j["leb_policy"]="padded";
    else if(o.leb_policy!=LebPolicy::canonical)error("operand.leb_policy","unknown enum value");
    return j;
}
Form read_form(const J& j,std::string_view p) {
    keys(j,p,{"id","mnemonic","fixed","mask","operands","modes","requires_features","excludes_features",
        "priority","canonical_rank","alias_of","syntax","effects","provenance","availability","external_codec","unavailable_reason"});
    Form f;
    f.id=text(required(j,p,"id"),path_of(p,"id"));
    f.mnemonic=text(required(j,p,"mnemonic"),path_of(p,"mnemonic"));
    f.availability=value_or(j,p,"availability",f.availability,availability);
    if(f.availability==Availability::codec) {
        f.fixed=bytes(required(j,p,"fixed"),path_of(p,"fixed"));
        f.mask=bytes(required(j,p,"mask"),path_of(p,"mask"));
    } else {
        f.fixed=value_or(j,p,"fixed",Bytes{},bytes);
        f.mask=value_or(j,p,"mask",Bytes{},bytes);
    }
    f.operands=array_or<Operand>(j,p,"operands",read_operand);
    f.modes=array_or<std::string>(j,p,"modes",text);
    f.requires_features=array_or<std::string>(j,p,"requires_features",text);
    f.excludes_features=array_or<std::string>(j,p,"excludes_features",text);
    f.priority=value_or(j,p,"priority",f.priority,small_signed<std::int32_t>);
    f.canonical_rank=value_or(j,p,"canonical_rank",f.canonical_rank,small_signed<std::int32_t>);
    f.alias_of=value_or(j,p,"alias_of",std::string{},text);
    f.syntax=value_or(j,p,"syntax",std::string{},text);
    f.effects=array_or<std::string>(j,p,"effects",text);
    f.provenance=value_or(j,p,"provenance",std::string{},text);
    f.external_codec=value_or(j,p,"external_codec",std::string{},text);
    f.unavailable_reason=value_or(j,p,"unavailable_reason",std::string{},text);
    return f;
}
J write_form(const Form& f) {
    return {{"id",f.id},{"mnemonic",f.mnemonic},{"fixed",hex(f.fixed)},{"mask",hex(f.mask)},
        {"operands",write_array(f.operands,write_operand)},{"modes",f.modes},
        {"requires_features",f.requires_features},{"excludes_features",f.excludes_features},
        {"priority",f.priority},{"canonical_rank",f.canonical_rank},{"alias_of",f.alias_of},
        {"syntax",f.syntax},{"effects",f.effects},{"provenance",f.provenance},
        {"availability",availability_name(f.availability)},{"external_codec",f.external_codec},
        {"unavailable_reason",f.unavailable_reason}};
}
LengthRule read_length_rule(const J& j,std::string_view p) {
    keys(j,p,{"fixed","mask","length"});
    return {bytes(required(j,p,"fixed"),path_of(p,"fixed")),
            bytes(required(j,p,"mask"),path_of(p,"mask")),
            small_unsigned<std::uint16_t>(required(j,p,"length"),path_of(p,"length"))};
}
J write_length_rule(const LengthRule& r) {
    return {{"fixed",hex(r.fixed)},{"mask",hex(r.mask)},{"length",r.length}};
}
Profile read_profile(const J& j) {
    constexpr std::string_view p="profile";
    keys(j,p,{"version","name","architecture","byte_order","max_bytes","modes","default_mode",
        "features","default_features","registers","forms","length_rules"});
    Profile v;
    v.version=small_unsigned<std::uint32_t>(required(j,p,"version"),"profile.version");
    if(v.version!=schema_version)error("profile.version","unsupported schema version");
    v.name=text(required(j,p,"name"),"profile.name");
    v.architecture=text(required(j,p,"architecture"),"profile.architecture");
    v.byte_order=value_or(j,p,"byte_order",v.byte_order,byte_order);
    v.max_bytes=value_or(j,p,"max_bytes",v.max_bytes,small_unsigned<std::uint16_t>);
    v.modes=array_or<std::string>(j,p,"modes",text);
    v.default_mode=value_or(j,p,"default_mode",std::string{},text);
    v.features=array_or<Feature>(j,p,"features",read_feature);
    v.default_features=array_or<std::string>(j,p,"default_features",text);
    v.registers=array_or<Register>(j,p,"registers",read_register);
    v.forms=array<Form>(required(j,p,"forms"),"profile.forms",read_form);
    v.length_rules=array_or<LengthRule>(j,p,"length_rules",read_length_rule);
    return v;
}
J write_profile(const Profile& v) {
    J j= {{"version",v.version},{"name",v.name},{"architecture",v.architecture},
        {"byte_order",byte_order_name(v.byte_order)},{"max_bytes",v.max_bytes},{"modes",v.modes},
        {"default_mode",v.default_mode},{"features",write_array(v.features,write_feature)},
        {"default_features",v.default_features},{"registers",write_array(v.registers,write_register)},
        {"forms",write_array(v.forms,write_form)}};
    if(!v.length_rules.empty())j["length_rules"]=write_array(v.length_rules,write_length_rule);
    return j;
}
void validated(const Profile& p) {
    auto v=validate(p);
    if(!v.ok()) {
        for(const auto& d:v.diagnostics)
            if(d.severity==Diagnostic::Severity::error)
                error("profile",d.code+" ["+d.subject+"]: "+d.message);
        error("profile","model validation failed");
    }
}
std::string dump(const J& j,bool pretty) {
    try {
        auto s=j.dump(pretty?2:-1);
        if(s.size()>hard_bytes)error("json","serialized output exceeds hard byte limit");
        return s;
    } catch(const SerializationError&) {throw;}
      catch(const J::exception& e) {error("json",e.what());}
}

ProfileOverlay read_overlay(const J& j) {
    constexpr std::string_view p="overlay";
    keys(j,p,{"version","name","max_bytes","default_mode","default_features","add_modes","remove_modes",
       "add_features","replace_features","remove_features","add_registers","replace_registers","remove_registers",
       "add_forms","replace_forms","remove_forms","length_rules"});
    ProfileOverlay o;
    o.version=small_unsigned<std::uint32_t>(required(j,p,"version"),"overlay.version");
    if(o.version!=schema_version)error("overlay.version","unsupported schema version");
    o.name=text(required(j,p,"name"),"overlay.name");
    if(o.name.empty())error("overlay.name","empty derived profile name");
    o.max_bytes=optional_value<std::uint16_t>(j,p,"max_bytes",small_unsigned<std::uint16_t>);
    o.default_mode=optional_value<std::string>(j,p,"default_mode",text);
    if(j.contains("default_features"))
        o.default_features=array<std::string>(j.at("default_features"),"overlay.default_features",text);
    o.add_modes=array_or<std::string>(j,p,"add_modes",text);
    o.remove_modes=array_or<std::string>(j,p,"remove_modes",text);
    o.add_features=array_or<Feature>(j,p,"add_features",read_feature);
    o.replace_features=array_or<Feature>(j,p,"replace_features",read_feature);
    o.remove_features=array_or<std::string>(j,p,"remove_features",text);
    o.add_registers=array_or<Register>(j,p,"add_registers",read_register);
    o.replace_registers=array_or<Register>(j,p,"replace_registers",read_register);
    o.remove_registers=array_or<RegisterKey>(j,p,"remove_registers",read_register_key);
    o.add_forms=array_or<Form>(j,p,"add_forms",read_form);
    o.replace_forms=array_or<Form>(j,p,"replace_forms",read_form);
    o.remove_forms=array_or<std::string>(j,p,"remove_forms",text);
    if(j.contains("length_rules"))
        o.length_rules=array<LengthRule>(j.at("length_rules"),"overlay.length_rules",read_length_rule);
    return o;
}
J write_overlay(const ProfileOverlay& o) {
    if(o.version!=schema_version)error("overlay.version","unsupported schema version");
    if(o.name.empty())error("overlay.name","empty derived profile name");
    J j={{"version",o.version},{"name",o.name},{"add_modes",o.add_modes},{"remove_modes",o.remove_modes},
        {"add_features",write_array(o.add_features,write_feature)},
        {"replace_features",write_array(o.replace_features,write_feature)},{"remove_features",o.remove_features},
        {"add_registers",write_array(o.add_registers,write_register)},
        {"replace_registers",write_array(o.replace_registers,write_register)},
        {"remove_registers",write_array(o.remove_registers,write_register_key)},
        {"add_forms",write_array(o.add_forms,write_form)},
        {"replace_forms",write_array(o.replace_forms,write_form)},{"remove_forms",o.remove_forms}};
    if(o.max_bytes)j["max_bytes"]=*o.max_bytes;
    if(o.default_mode)j["default_mode"]=*o.default_mode;
    if(o.default_features)j["default_features"]=*o.default_features;
    if(o.length_rules)j["length_rules"]=write_array(*o.length_rules,write_length_rule);
    return j;
}
std::uint32_t crc32c(std::span<const std::uint8_t> b) {
    // Castagnoli reflected polynomial. Integrity check, not authentication.
    std::uint32_t crc=0xffffffffu;
    for(auto x:b){
        crc^=x;
        for(unsigned i=0;i<8;i++)crc=(crc>>1)^(0x82f63b78u & (0u-(crc&1u)));
    }
    return ~crc;
}
void put_le(Bytes& out,std::uint64_t n,unsigned count) {
    for(unsigned i=0;i<count;++i)out.push_back(static_cast<std::uint8_t>(n>>(i*8)));
}
std::uint64_t get_le(std::span<const std::uint8_t> in,std::size_t off,unsigned count) {
    std::uint64_t n=0;
    for(unsigned i=0;i<count;++i)n|=std::uint64_t(in[off+i])<<(i*8);
    return n;
}
bool binary_magic(std::span<const std::uint8_t> in) {
    return in.size()>=magic.size()&&std::equal(magic.begin(),magic.end(),in.begin());
}
std::string_view byte_text(std::span<const std::uint8_t> b) {
    if(b.empty())return {};
    return {reinterpret_cast<const char*>(b.data()),b.size()};
}
}
std::string to_json(const Profile& p,bool pretty) {
    validated(p);
    auto j=write_profile(p);
    // Constructing a JSON object in memory does not detect raw NUL or a
    // text longer than the reader bound. Reuse schema checks before output.
    (void)read_profile(j);
    return dump(j,pretty);
}
Profile from_json(std::string_view src,SerializationLimits limits) {
    auto p=read_profile(parse(src,limits));validated(p);return p;
}
Bytes to_binary(const Profile& p) {
    auto str=to_json(p,false);
    if(str.size()>hard_bytes-binary_header)error("binary","payload exceeds hard byte limit");
    auto payload=std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(str.data()),str.size());
    Bytes out;out.reserve(binary_header+str.size());
    out.insert(out.end(),magic.begin(),magic.end());
    put_le(out,schema_version,4);
    put_le(out,payload.size(),8);
    put_le(out,crc32c(payload),4);
    out.insert(out.end(),payload.begin(),payload.end());
    return out;
}
Profile from_binary(std::span<const std::uint8_t> in,SerializationLimits limits) {
    check_limits(limits);
    if(in.size()>limits.max_bytes)error("binary","input byte limit exceeded");
    if(in.size()<binary_header||!binary_magic(in))error("binary","invalid or truncated header");
    if(get_le(in,8,4)!=schema_version)error("binary.version","unsupported version");
    if(get_le(in,12,8)!=in.size()-binary_header)error("binary","payload length mismatch");
    auto payload=in.subspan(binary_header);
    if(get_le(in,20,4)!=crc32c(payload))error("binary","payload CRC32C mismatch");
    auto p=from_json(byte_text(payload),limits);
    if(to_json(p,false)!=byte_text(payload))error("binary","payload is not canonical EDIR JSON");
    return p;
}
Profile load_profile(const std::filesystem::path& path,SerializationLimits limits) {
    check_limits(limits);
    std::ifstream in(path,std::ios::binary);
    if(!in)error("file","unable to open profile");
    Bytes contents;
    std::array<char,4096> buf{};
    while(in) {
        in.read(buf.data(),std::streamsize(buf.size()));
        auto n=in.gcount();
        if(std::size_t(n)>limits.max_bytes-contents.size())error("file","input byte limit exceeded");
        auto data=reinterpret_cast<const std::uint8_t*>(buf.data());
        contents.insert(contents.end(),data,data+n);
    }
    if(in.bad()||!in.eof())error("file","unable to read profile");
    return binary_magic(contents)?from_binary(contents,limits):from_json(byte_text(contents),limits);
}
void save_profile(const std::filesystem::path& path,const Profile& p,bool binary) {
    std::string text_buffer;
    Bytes data;
    if(binary)data=to_binary(p);else text_buffer=to_json(p,true);
    auto source=binary?byte_text(data):std::string_view(text_buffer);
    if(source.size()>std::size_t(std::numeric_limits<std::streamsize>::max()))
        error("file","output exceeds stream size");
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if(!out)error("file","unable to open destination");
    out.write(source.data(),static_cast<std::streamsize>(source.size()));
    out.close();
    if(!out)error("file","unable to write profile");
}
std::string overlay_to_json(const ProfileOverlay& o,bool pretty) {
    auto j=write_overlay(o);
    (void)read_overlay(j);
    return dump(j,pretty);
}
ProfileOverlay overlay_from_json(std::string_view src,SerializationLimits limits) {
    return read_overlay(parse(src,limits));
}
} // namespace edir
