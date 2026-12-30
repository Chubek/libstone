#ifndef LAZULI_STDLIB_EXTRA_HPP
#define LAZULI_STDLIB_EXTRA_HPP
#include "core.hpp"
#include <array>
#include <charconv>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace lazuli {
namespace extra_detail {
using Args=Value::Array;
inline Value num(std::size_t n){return Value(static_cast<std::int64_t>(n));}
inline Value string(std::string s){return Value::string(std::move(s));}
inline const std::string& str(const Value& v){if(!v.is_string())throw Error("expected String","TypeError");return v.as_string();}
inline void bind(Registry& r,const char* cls,const char* name,std::size_t min,std::size_t max,NativeFunction f){r.method(cls,name,[min,max,f=std::move(f)](NativeContext& c,const Value& s,const Args& a,const Value& b){arity(a,min,max);c.tick();return f(c,s,a,b);});}
inline void mutable_object(const Value& s){if(s.frozen())throw Error("cannot modify frozen object","FrozenError");}
inline void bound(NativeContext& c,std::size_t n){if(n>c.limits().max_source||n>c.limits().max_collection)throw Error("string scanner/template size limit exceeded","RangeError");}
inline std::size_t state(const Value& s,const char* name){auto i=s.ptr()->ivars.find(name);if(i==s.ptr()->ivars.end())return 0;return static_cast<std::size_t>(i->second.as_int());}
inline void state(const Value& s,const char* name,std::size_t n){s.ptr()->ivars[name]=num(n);}
inline Value scanner(const Value& source,bool fixed=false){auto v=Value::instance("StringScanner");v.ptr()->first=source;v.ptr()->exclusive=fixed;return v;}
inline std::size_t pos(const Value& s){return state(s,"pos");}
inline std::size_t cursor(const Value& s){return std::min(pos(s),str(s.ptr()->first).size());}
inline void clear_match(const Value& s){s.ptr()->last={};}
inline void record(const Value& s,std::size_t begin,std::size_t end,Args groups,bool advance){state(s,"previous",pos(s));state(s,"begin",begin);state(s,"end",end);s.ptr()->last=Value::array(std::move(groups));if(advance)state(s,"pos",end);}
inline std::size_t length(const Value& v){auto n=v.as_int();if(n<0)throw Error("negative length","ArgumentError");return static_cast<std::size_t>(n);}
inline Value scan(NativeContext& c,const Value& s,const Value& p,bool anchored,bool advance,bool return_string){
    mutable_object(s);const auto& source=str(s.ptr()->first);bound(c,source.size());const auto at=pos(s);clear_match(s);if(at>source.size())return {};
    std::size_t start=0,end=0;Args groups;
    if(p.is_string()) {const auto& pattern=str(p);bound(c,pattern.size());start=source.find(pattern,at);if(start==std::string::npos||(anchored&&start!=at))return {};end=start+pattern.size();groups.push_back(string(pattern));}
    else if(p.is_object()&&p.ptr()->kind==ObjectKind::Regex){
        std::string_view text=source;const auto fixed=s.ptr()->exclusive;std::size_t base=0,from=0;
        if(fixed){auto offsets=core_detail::offsets(text);auto i=std::lower_bound(offsets.begin(),offsets.end(),at);if(i==offsets.end()||*i!=at)throw Error("scanner position splits UTF-8 character","ArgumentError");from=static_cast<std::size_t>(i-offsets.begin());}
        else {base=at;text.remove_prefix(at);}
        core_detail::regex_detail::Search engine(c,p,text);auto m=engine.find(from);if(!m)return {};
        start=base+engine.byte(m->caps[0]);end=base+engine.byte(m->caps[1]);if(anchored&&start!=at)return {};
        groups=engine.data(text,p,*m).ptr()->items;
    }else throw Error("expected String or Regexp","TypeError");
    record(s,start,end,std::move(groups),advance);return return_string?string(source.substr(at,end-at)):num(end-at);
}
inline void load_strscan(Registry& r){r.constant("StringScanner",Value::class_ref("StringScanner"));
    bind(r,"Class:StringScanner","new",1,2,[](auto& c,auto const&,auto const& a,auto const&){bound(c,str(a[0]).size());bool fixed=false;if(a.size()==2){if(a[1].is_hash()){for(auto& [k,v]:a[1].hash_items())if(k.to_s()=="fixed_anchor")fixed=v.truthy();else throw Error("unknown StringScanner option","ArgumentError");}else if(!a[1].is_bool())throw Error("unsupported StringScanner option","ArgumentError");}return scanner(a[0],fixed);});
    for(auto name:{"pos","pointer"})bind(r,"StringScanner",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return num(pos(s));});
    for(auto name:{"pos=","pointer="})bind(r,"StringScanner",name,1,1,[](auto&,auto const& s,auto const& a,auto const&){mutable_object(s);auto n=a[0].as_int(),size=static_cast<std::int64_t>(str(s.ptr()->first).size());if(n<0)n+=size;if(n<0||n>size)throw Error("index out of range","RangeError");state(s,"pos",static_cast<std::size_t>(n));clear_match(s);return a[0];});
    bind(r,"StringScanner","charpos",0,0,[](auto&,auto const& s,auto const&,auto const&){return num(core_detail::offsets(std::string_view(str(s.ptr()->first)).substr(0,cursor(s))).size()-1);});
    bind(r,"StringScanner","fixed_anchor?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(s.ptr()->exclusive);});
    bind(r,"StringScanner","string",0,0,[](auto&,auto const& s,auto const&,auto const&){return s.ptr()->first;});
    bind(r,"StringScanner","string=",1,1,[](auto& c,auto const& s,auto const& a,auto const&){mutable_object(s);bound(c,str(a[0]).size());s.ptr()->first=a[0];state(s,"pos",0);clear_match(s);return a[0];});
    for(auto name:{"eos?","empty?"})bind(r,"StringScanner",name,0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(pos(s)>=str(s.ptr()->first).size());});
    bind(r,"StringScanner","rest?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(pos(s)<str(s.ptr()->first).size());});
    bind(r,"StringScanner","rest",0,0,[](auto&,auto const& s,auto const&,auto const&){return string(str(s.ptr()->first).substr(cursor(s)));});
    bind(r,"StringScanner","rest_size",0,0,[](auto&,auto const& s,auto const&,auto const&){return num(str(s.ptr()->first).size()-cursor(s));});
    bind(r,"StringScanner","peek",1,1,[](auto&,auto const& s,auto const& a,auto const&){return string(str(s.ptr()->first).substr(cursor(s),length(a[0])));});
    for(auto name:{"bol?","beginning_of_line?"})bind(r,"StringScanner",name,0,0,[](auto&,auto const& s,auto const&,auto const&){auto p=pos(s);auto& text=str(s.ptr()->first);return p>text.size()?Value{}:Value(p==0||text[p-1]=='\n');});
    bind(r,"StringScanner","reset",0,0,[](auto&,auto const& s,auto const&,auto const&){mutable_object(s);state(s,"pos",0);clear_match(s);return s;});
    for(auto name:{"terminate","clear"})bind(r,"StringScanner",name,0,0,[](auto&,auto const& s,auto const&,auto const&){mutable_object(s);state(s,"pos",str(s.ptr()->first).size());clear_match(s);return s;});
    bind(r,"StringScanner","unscan",0,0,[](auto&,auto const& s,auto const&,auto const&){mutable_object(s);if(s.ptr()->last.is_nil())throw Error("unscan failed: previous match had failed","StringScanner::Error");state(s,"pos",state(s,"previous"));clear_match(s);return s;});
    for(auto name:{"concat","<<"})bind(r,"StringScanner",name,1,1,[](auto& c,auto const& s,auto const& a,auto const&){mutable_object(s);auto& text=s.ptr()->first.mutable_string();auto suffix=str(a[0]);if(suffix.size()>c.limits().max_source||text.size()>c.limits().max_source-suffix.size())throw Error("scanner string limit","RangeError");text+=suffix;return s;});
    for(auto name:{"scan","skip","check","match?","scan_until","skip_until","check_until","exist?"})bind(r,"StringScanner",name,1,1,[name](auto& c,auto const& s,auto const& a,auto const&){std::string_view n=name;bool anchor=n=="scan"||n=="skip"||n=="check"||n=="match?",adv=n=="scan"||n=="skip"||n=="scan_until"||n=="skip_until",text=n=="scan"||n=="check"||n=="scan_until"||n=="check_until";return scan(c,s,a[0],anchor,adv,text);});
    for(auto name:{"scan_full","search_full"})bind(r,"StringScanner",name,3,3,[name](auto& c,auto const& s,auto const& a,auto const&){return scan(c,s,a[0],std::string_view(name)=="scan_full",a[1].truthy(),a[2].truthy());});
    for(auto name:{"get_byte","getch"})bind(r,"StringScanner",name,0,0,[name](auto&,auto const& s,auto const&,auto const&){mutable_object(s);clear_match(s);auto at=cursor(s);auto& source=str(s.ptr()->first);if(at==source.size())return Value{};std::size_t n=1;if(std::string_view(name)=="getch"){auto off=core_detail::offsets(std::string_view(source).substr(at));n=off[1];}auto result=string(source.substr(at,n));record(s,at,at+n,{result},true);return result;});
    bind(r,"StringScanner","matched?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(!s.ptr()->last.is_nil());});
    bind(r,"StringScanner","matched",0,0,[](auto&,auto const& s,auto const&,auto const&){return s.ptr()->last.is_nil()?Value{}:s.ptr()->last.array_items().front();});
    bind(r,"StringScanner","matched_size",0,0,[](auto&,auto const& s,auto const&,auto const&){return s.ptr()->last.is_nil()?Value{}:num(str(s.ptr()->last.array_items().front()).size());});
    bind(r,"StringScanner","size",0,0,[](auto&,auto const& s,auto const&,auto const&){return s.ptr()->last.is_nil()?Value{}:num(s.ptr()->last.array_items().size());});
    bind(r,"StringScanner","captures",0,0,[](auto&,auto const& s,auto const&,auto const&){if(s.ptr()->last.is_nil())return Value{};auto& a=s.ptr()->last.array_items();return Value::array(Args(a.begin()+1,a.end()));});
    bind(r,"StringScanner","[]",1,1,[](auto&,auto const& s,auto const& a,auto const&){if(s.ptr()->last.is_nil())return Value{};auto& groups=s.ptr()->last.array_items();auto n=a[0].as_int();if(n<0)n+=static_cast<std::int64_t>(groups.size());return n<0||static_cast<std::size_t>(n)>=groups.size()?Value{}:groups[static_cast<std::size_t>(n)];});
    for(auto name:{"pre_match","post_match"})bind(r,"StringScanner",name,0,0,[name](auto&,auto const& s,auto const&,auto const&){if(s.ptr()->last.is_nil())return Value{};auto& text=str(s.ptr()->first);return string(std::string_view(name)=="pre_match"?text.substr(0,state(s,"begin")):text.substr(std::min(state(s,"end"),text.size())));});
}

struct IP {std::array<std::uint8_t,16> bytes{};unsigned width=128,prefix=128;};
[[noreturn]] inline void bad_ip(){throw Error("invalid IP address","IPAddr::InvalidAddressError");}
inline unsigned decimal(std::string_view s,unsigned max){if(s.empty())bad_ip();unsigned n{};auto parsed=std::from_chars(s.data(),s.data()+s.size(),n);if(parsed.ec!=std::errc{}||parsed.ptr!=s.data()+s.size()||n>max)bad_ip();return n;}
inline std::array<std::uint8_t,4> ipv4(std::string_view s){std::array<std::uint8_t,4> a{};for(unsigned i=0;i<4;++i){auto n=s.find('.');auto part=s.substr(0,n);if((n==s.npos)!=(i==3)||part.size()>1&&part.front()=='0')bad_ip();a[i]=static_cast<std::uint8_t>(decimal(part,255));if(n!=s.npos)s.remove_prefix(n+1);}return a;}
inline std::vector<unsigned> groups(std::string_view s,bool allow_v4){std::vector<unsigned> out;if(s.empty())return out;while(true){auto n=s.find(':');auto part=s.substr(0,n);if(part.empty())bad_ip();if(part.find('.')!=part.npos){if(!allow_v4||n!=s.npos)bad_ip();auto a=ipv4(part);out.push_back((a[0]<<8)|a[1]);out.push_back((a[2]<<8)|a[3]);}else{if(part.size()>4)bad_ip();unsigned value{};auto parsed=std::from_chars(part.data(),part.data()+part.size(),value,16);if(parsed.ec!=std::errc{}||parsed.ptr!=part.data()+part.size())bad_ip();out.push_back(value);}if(out.size()>8)bad_ip();if(n==s.npos)break;s.remove_prefix(n+1);}return out;}
inline IP address(std::string_view s){IP a;if(s.size()>2&&s.front()=='['&&s.back()==']'){s.remove_prefix(1);s.remove_suffix(1);if(s.find(':')==s.npos)bad_ip();}if(s.find(':')==s.npos){a.width=a.prefix=32;auto b=ipv4(s);std::copy(b.begin(),b.end(),a.bytes.begin());return a;}auto pair=s.find("::");std::vector<unsigned> words;if(pair==s.npos){words=groups(s,true);if(words.size()!=8)bad_ip();}else{if(s.find("::",pair+2)!=s.npos)bad_ip();auto left=groups(s.substr(0,pair),false),right=groups(s.substr(pair+2),true);if(left.size()+right.size()>=8)bad_ip();words=left;words.resize(8-right.size(),0);words.insert(words.end(),right.begin(),right.end());}for(unsigned i=0;i<8;++i){a.bytes[i*2]=static_cast<std::uint8_t>(words[i]>>8);a.bytes[i*2+1]=static_cast<std::uint8_t>(words[i]);}return a;}
inline void mask(IP& a,unsigned prefix){if(prefix>a.width)bad_ip();a.prefix=prefix;for(unsigned i=prefix;i<a.width;++i)a.bytes[i/8]&=static_cast<std::uint8_t>(~(0x80u>>(i%8)));}
inline unsigned prefix_of(std::string_view s,unsigned width){if(s.find_first_of(":.")==s.npos)return decimal(s,width);auto a=address(s);if(a.width!=width)bad_ip();unsigned n=0;bool zero=false;for(unsigned i=0;i<width;++i){bool bit=(a.bytes[i/8]&(0x80u>>(i%8)))!=0;if(bit&&zero)bad_ip();if(!bit)zero=true;else ++n;}return n;}
inline IP parse_ip(std::string_view s){if(s.empty()||s.size()>128||s.find('%')!=s.npos)bad_ip();auto slash=s.find('/');auto a=address(s.substr(0,slash));if(slash!=s.npos)mask(a,prefix_of(s.substr(slash+1),a.width));return a;}
inline Value ip_value(const IP& a){auto v=Value::instance("IPAddr");v.ptr()->text.assign(reinterpret_cast<const char*>(a.bytes.data()),a.width/8);v.ptr()->flags=std::to_string(a.width);v.ptr()->ivars["prefix"]=num(a.prefix);return v;}
inline IP ip_value(const Value& v){if(v.is_string())return parse_ip(str(v));if(v.class_name()!="IPAddr")throw Error("expected IPAddr or String","TypeError");IP a;a.width=v.ptr()->flags=="32"?32:128;a.prefix=static_cast<unsigned>(state(v,"prefix"));if(v.ptr()->text.size()!=a.width/8||a.prefix>a.width)bad_ip();std::memcpy(a.bytes.data(),v.ptr()->text.data(),a.width/8);return a;}
inline std::string dotted(const IP& a,unsigned start){std::string out;for(unsigned i=0;i<4;++i){if(i)out+='.';out+=std::to_string(a.bytes[start+i]);}return out;}
inline bool mapped(const IP& a){return a.width==128&&std::all_of(a.bytes.begin(),a.bytes.begin()+10,[](auto x){return x==0;})&&a.bytes[10]==255&&a.bytes[11]==255;}
inline bool compat(const IP& a){return a.width==128&&std::all_of(a.bytes.begin(),a.bytes.begin()+12,[](auto x){return x==0;})&&(a.bytes[12]||a.bytes[13]||a.bytes[14]||a.bytes[15]>1);}
inline std::string format_ip(const IP& a,bool full=false){if(a.width==32)return dotted(a,0);if(!full&&mapped(a))return "::ffff:"+dotted(a,12);if(!full&&compat(a))return "::"+dotted(a,12);std::array<unsigned,8>w{};for(unsigned i=0;i<8;++i)w[i]=(a.bytes[2*i]<<8)|a.bytes[2*i+1];unsigned best=8,len=1;if(!full)for(unsigned i=0;i<8;){if(w[i]){++i;continue;}auto j=i;while(j<8&&!w[j])++j;if(j-i>len){best=i;len=j-i;}i=j;}std::ostringstream o;o<<std::hex;std::string out;for(unsigned i=0;i<8;){if(i==best){out+="::";i+=len;continue;}if(!out.empty()&&out.back()!=':')out+=':';o.str("");o.clear();if(full)o<<std::setfill('0')<<std::setw(4);o<<w[i++];out+=o.str();}return out;}
inline bool contains(const IP& network,const IP& other){if(network.width!=other.width||other.prefix<network.prefix)return false;auto masked=other,base=network;mask(masked,network.prefix);mask(base,network.prefix);return masked.bytes==base.bytes;}
inline IP from_int(BigInt n,unsigned width){IP a;a.width=a.prefix=width;if(n.sign()<0||n>=(BigInt(1)<<width))bad_ip();for(unsigned i=width/8;i-->0;){a.bytes[i]=static_cast<std::uint8_t>((n%BigInt(256)).to_int64());n=n>>8;}return a;}
inline BigInt to_int(const IP& a){BigInt result;for(unsigned i=0;i<a.width/8;++i)result=(result<<8)+BigInt(a.bytes[i]);return result;}
inline IP operand(const Value& v,unsigned width){return v.is_int()?from_int(v.as_bigint(),width):ip_value(v);}
inline IP netmask(IP a){a.bytes.fill(0);for(unsigned i=0;i<a.prefix;++i)a.bytes[i/8]|=0x80u>>(i%8);return a;}
inline void load_ipaddr(Registry& r){r.constant("IPAddr",Value::class_ref("IPAddr"));
    bind(r,"Class:IPAddr","new",0,2,[](auto&,auto const&,auto const& a,auto const&){IP ip;if(a.empty())return ip_value(ip);if(a[0].is_int()){if(a.size()!=2)throw Error("numeric address requires family","ArgumentError");auto family=a[1].as_int();if(family!=2&&family!=10)bad_ip();ip.width=ip.prefix=family==2?32:128;auto n=a[0].as_bigint();if(n.sign()<0||n>=(BigInt(1)<<ip.width))bad_ip();for(unsigned i=ip.width/8;i-->0;){ip.bytes[i]=static_cast<std::uint8_t>((n%BigInt(256)).to_int64());n=n>>8;}return ip_value(ip);}ip=parse_ip(str(a[0]));if(a.size()==2&&a[1].as_int()!=(ip.width==32?2:10)&&a[1].as_int()!=0)bad_ip();return ip_value(ip);});
    for(auto name:{"to_s","to_string"})bind(r,"IPAddr",name,0,0,[name](auto&,auto const& s,auto const&,auto const&){return string(format_ip(ip_value(s),std::string_view(name)=="to_string"));});
    bind(r,"IPAddr","inspect",0,0,[](auto&,auto const& s,auto const&,auto const&){auto a=ip_value(s);return string(std::string("#<IPAddr: ")+(a.width==32?"IPv4:":"IPv6:")+format_ip(a,true)+"/"+format_ip(netmask(a),true)+">");});
    bind(r,"IPAddr","prefix",0,0,[](auto&,auto const& s,auto const&,auto const&){return num(ip_value(s).prefix);});
    bind(r,"IPAddr","family",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(ip_value(s).width==32?2:10);});
    for(auto name:{"ipv4?","ipv6?"})bind(r,"IPAddr",name,0,0,[name](auto&,auto const& s,auto const&,auto const&){return Value(ip_value(s).width==(std::string_view(name)=="ipv4?"?32u:128u));});
    bind(r,"IPAddr","ipv4_mapped?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(mapped(ip_value(s)));});
    bind(r,"IPAddr","ipv4_compat?",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value(compat(ip_value(s)));});
    for(auto name:{"ipv4_mapped","ipv4_compat"})bind(r,"IPAddr",name,0,0,[name](auto&,auto const& s,auto const&,auto const&){auto old=ip_value(s);if(old.width!=32)bad_ip();IP a;a.prefix=old.prefix+96;std::copy(old.bytes.begin(),old.bytes.begin()+4,a.bytes.begin()+12);if(std::string_view(name)=="ipv4_mapped")a.bytes[10]=a.bytes[11]=255;return ip_value(a);});
    bind(r,"IPAddr","native",0,0,[](auto&,auto const& s,auto const&,auto const&){auto a=ip_value(s);if(!mapped(a)&&!compat(a))return ip_value(a);IP b;b.width=32;b.prefix=a.prefix>96?a.prefix-96:0;std::copy(a.bytes.begin()+12,a.bytes.end(),b.bytes.begin());mask(b,b.prefix);return ip_value(b);});
    for(auto name:{"include?","==="})bind(r,"IPAddr",name,1,1,[](auto&,auto const& s,auto const& a,auto const&){auto ip=ip_value(s);return Value(contains(ip,operand(a[0],ip.width)));});
    for(auto name:{"==","eql?"})bind(r,"IPAddr",name,1,1,[name](auto&,auto const& s,auto const& a,auto const&){if(!a[0].is_string()&&a[0].class_name()!="IPAddr")return Value(false);auto x=ip_value(s);try{auto y=ip_value(a[0]);return Value(x.width==y.width&&x.bytes==y.bytes&&(std::string_view(name)!="eql?"||x.prefix==y.prefix));}catch(const Error&){return Value(false);}});
    bind(r,"IPAddr","mask",1,1,[](auto&,auto const& s,auto const& a,auto const&){auto ip=ip_value(s);auto n=a[0].is_int()?a[0].as_int():static_cast<std::int64_t>(prefix_of(str(a[0]),ip.width));if(n<0||n>ip.width)bad_ip();mask(ip,static_cast<unsigned>(n));return ip_value(ip);});
    bind(r,"IPAddr","netmask",0,0,[](auto&,auto const& s,auto const&,auto const&){return string(format_ip(netmask(ip_value(s))));});
    bind(r,"IPAddr","to_i",0,0,[](auto&,auto const& s,auto const&,auto const&){return Value::integer(to_int(ip_value(s)));});
    for(auto name:{"&","|"})bind(r,"IPAddr",name,1,1,[name](auto&,auto const& s,auto const& a,auto const&){auto x=ip_value(s),y=operand(a[0],x.width);if(x.width!=y.width)bad_ip();for(unsigned i=0;i<x.width/8;++i)x.bytes[i]=std::string_view(name)=="&"?x.bytes[i]&y.bytes[i]:x.bytes[i]|y.bytes[i];return ip_value(x);});
    bind(r,"IPAddr","~",0,0,[](auto&,auto const& s,auto const&,auto const&){auto a=ip_value(s);for(unsigned i=0;i<a.width/8;++i)a.bytes[i]=static_cast<std::uint8_t>(~a.bytes[i]);return ip_value(a);});
    for(auto name:{"<<",">>"})bind(r,"IPAddr",name,1,1,[name](auto&,auto const& s,auto const& a,auto const&){auto x=ip_value(s);auto n=a[0].as_int();bool left=std::string_view(name)=="<<";if(n<0)left=!left;auto bits=n<0?std::uint64_t(0)-static_cast<std::uint64_t>(n):static_cast<std::uint64_t>(n);auto v=to_int(x);if(bits>=x.width)v=BigInt{};else if(left)v=(v<<bits)%(BigInt(1)<<x.width);else v=v>>bits;auto result=from_int(std::move(v),x.width);result.prefix=x.prefix;return ip_value(result);});
    bind(r,"Class:IPAddr","new_ntoh",1,1,[](auto&,auto const&,auto const& a,auto const&){auto& text=str(a[0]);if(text.size()!=4&&text.size()!=16)bad_ip();IP ip;ip.width=ip.prefix=static_cast<unsigned>(text.size()*8);std::memcpy(ip.bytes.data(),text.data(),text.size());return ip_value(ip);});
    bind(r,"IPAddr","hton",0,0,[](auto&,auto const& s,auto const&,auto const&){return string(s.ptr()->text);});
    bind(r,"IPAddr","reverse",0,0,[](auto&,auto const& s,auto const&,auto const&){auto ip=ip_value(s);std::string out;if(ip.width==32){for(unsigned i=4;i-->0;)out+=std::to_string(ip.bytes[i])+".";return string(out+"in-addr.arpa");}constexpr char hex[]="0123456789abcdef";for(unsigned i=16;i-->0;){out+=hex[ip.bytes[i]&15];out+='.';out+=hex[ip.bytes[i]>>4];out+='.';}return string(out+"ip6.arpa");});
}

// A real ERB-style source compiler. Execution happens only through an
// explicit result call or host-selected evaluation of the emitted source.
inline std::string quote(std::string_view text){std::string out="'";for(char ch:text){if(ch=='\''||ch=='\\')out+='\\';out+=ch;}out+='\'';return out;}
inline std::string compile_erb(NativeContext& c,std::string_view text){bound(c,text.size());std::string out="_erbout = ''\n";std::size_t at=0;auto append=[&](std::string_view s){if(s.size()>c.limits().max_source||out.size()>c.limits().max_source-s.size())throw Error("ERB generated source exceeds limit","RangeError");out+=s;};auto literal=[&](std::string_view s){if(!s.empty()){append("_erbout << ");append(quote(s));append("\n");}};
    while(at<text.size()){c.tick();auto open=text.find("<%",at);if(open==text.npos){literal(text.substr(at));break;}literal(text.substr(at,open-at));if(text.substr(open,3)=="<%%"){literal("<%");at=open+3;continue;}auto end=text.find("%>",open+2);if(end==text.npos)throw Error("unterminated ERB tag","SyntaxError");auto body=text.substr(open+2,end-open-2);if(!body.empty()&&body.front()=='#'){}else if(!body.empty()&&body.front()=='='){body.remove_prefix(1);append("_erbout << (");append(body);append(").to_s\n");}else{append(body);append("\n");}at=end+2;}
    append("_erbout\n");return out;
}
inline void load_erb(Registry& r){r.constant("ERB",Value::class_ref("ERB"));r.constant("ERB::Util",Value::class_ref("ERB::Util",true));
    for(auto name:{"h","html_escape","u","url_encode"})bind(r,"Class:ERB::Util",name,1,1,[name](auto& c,auto const&,auto const& a,auto const&){auto text=a[0].to_s();bound(c,text.size());std::string out;auto html=std::string_view(name)=="h"||std::string_view(name)=="html_escape";constexpr char hex[]="0123456789ABCDEF";for(unsigned char ch:text){c.tick();if(html){switch(ch){case '&':out+="&amp;";break;case '<':out+="&lt;";break;case '>':out+="&gt;";break;case '\'':out+="&#39;";break;case '"':out+="&quot;";break;default:out+=static_cast<char>(ch);}}else if((ch>='a'&&ch<='z')||(ch>='A'&&ch<='Z')||(ch>='0'&&ch<='9')||ch=='-'||ch=='.'||ch=='_'||ch=='~')out+=static_cast<char>(ch);else{out+='%';out+=hex[ch>>4];out+=hex[ch&15];}if(out.size()>c.limits().max_source)throw Error("ERB escaped output exceeds limit","RangeError");}return string(std::move(out));});
    bind(r,"Class:ERB","new",1,1,[](auto& c,auto const&,auto const& a,auto const&){auto result=Value::instance("ERB");result.ptr()->text=compile_erb(c,str(a[0]));return result;});
    bind(r,"ERB","src",0,0,[](auto&,auto const& s,auto const&,auto const&){return string(s.ptr()->text);});
    bind(r,"ERB","filename",0,0,[](auto&,auto const& s,auto const&,auto const&){return s.ptr()->first;});
    bind(r,"ERB","filename=",1,1,[](auto&,auto const& s,auto const& a,auto const&){mutable_object(s);if(!a[0].is_nil())(void)str(a[0]);s.ptr()->first=a[0];return a[0];});
    bind(r,"ERB","result",0,1,[](auto& c,auto const& s,auto const& a,auto const&)->Value{if(!a.empty()&&!a[0].is_nil())throw Error("explicit Binding unsupported","NotImplementedError");return c.evaluate_toplevel(s.ptr()->text);});
    bind(r,"ERB","result_with_hash",1,1,[](auto& c,auto const& s,auto const& a,auto const&)->Value{if(!a[0].is_hash())throw Error("expected Hash","TypeError");return c.evaluate_toplevel(s.ptr()->text,a[0]);});
}
} // namespace extra_detail
inline void install_extra_stdlib(Registry& r){r.feature("strscan",extra_detail::load_strscan);r.feature("ipaddr",extra_detail::load_ipaddr);r.feature("erb",extra_detail::load_erb);}
} // namespace lazuli
#endif
