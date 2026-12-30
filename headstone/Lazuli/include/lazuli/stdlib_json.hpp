#ifndef LAZULI_STDLIB_JSON_HPP
#define LAZULI_STDLIB_JSON_HPP
#include "runtime.hpp"
#include "stdlib_text.hpp"
#include <charconv>
#include <set>
#include <map>
#include <string>
namespace lazuli::stdlib_detail {
inline void utf8_append(std::string& out,std::uint32_t c) {
    if(c>0x10ffff||(c>=0xd800&&c<=0xdfff))throw Error("invalid Unicode scalar","JSON::ParserError");
    if(c<0x80) out+=char(c);
    else if(c<0x800){out+=char(0xc0|(c>>6));out+=char(0x80|(c&63));}
    else if(c<0x10000){out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
    else{out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&63));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
}
inline bool valid_utf8(std::string_view s) {
    for(std::size_t p=0;p<s.size();) {
        auto c=static_cast<unsigned char>(s[p++]); if(c<128)continue;
        unsigned n; std::uint32_t x,min;
        if(c>=0xc2&&c<=0xdf){n=1;x=c&31;min=128;}
        else if(c>=0xe0&&c<=0xef){n=2;x=c&15;min=2048;}
        else if(c>=0xf0&&c<=0xf4){n=3;x=c&7;min=65536;}
        else return false;
        if(n>s.size()-p)return false;
        for(unsigned j=0;j<n;++j){c=static_cast<unsigned char>(s[p++]);if((c&0xc0)!=0x80)return false;x=(x<<6)|(c&63);}
        if(x<min||x>0x10ffff||(x>=0xd800&&x<=0xdfff))return false;
    }
    return true;
}
class JsonReader {
    NativeContext& ctx_;
    std::string_view s_;
    std::size_t at_{}, depth_{}, max_depth_{};
    bool symbols_{};
    [[noreturn]] void fail(const char* msg)const {throw Error(std::string(msg)+" at byte "+std::to_string(at_),"JSON::ParserError");}
    struct Guard{std::size_t& depth;~Guard(){--depth;}};
    void ws(){while(at_<s_.size()&&(s_[at_]==' '||s_[at_]=='\r'||s_[at_]=='\n'||s_[at_]=='\t'))++at_;}
    bool take(char c){ws();if(at_<s_.size()&&s_[at_]==c){++at_;return true;}return false;}
    void need(char c){if(!take(c))fail("expected JSON delimiter");}
    unsigned hex4() {
        unsigned n=0;for(int i=0;i<4;++i){if(at_==s_.size()||hexvalue(s_[at_])<0)fail("invalid Unicode escape");n=(n<<4)|unsigned(hexvalue(s_[at_++]));}return n;
    }
    std::string string(){
        need('"');std::string value;
        while(at_<s_.size()) {
            auto c=static_cast<unsigned char>(s_[at_++]);
            if(c=='"'){if(!valid_utf8(value))fail("invalid UTF-8");return value;}
            if(c<0x20)fail("control byte in string");
            if(c!='\\'){value+=char(c);continue;}
            if(at_==s_.size())fail("truncated escape");
            switch(s_[at_++]){
                case '"':value+='"';break;case '\\':value+='\\';break;case '/':value+='/';break;
                case 'b':value+='\b';break;case 'f':value+='\f';break;case 'r':value+='\r';break;
                case 'n':value+='\n';break;case 't':value+='\t';break;
                case 'u':{unsigned x=hex4();if(x>=0xd800&&x<=0xdbff){
                    if(s_.substr(at_,2)!="\\u")fail("unpaired high surrogate");
                    at_+=2;
                    auto y=hex4();
                    if(y<0xdc00||y>0xdfff)fail("unpaired high surrogate");
                    x=0x10000+((x-0xd800)<<10)+(y-0xdc00);
                } utf8_append(value,x);break;}
                default:fail("invalid JSON escape");
            }
        }
        fail("unterminated string");
    }
    Value number(){
        auto begin=at_;
        if(s_[at_]=='-')++at_;
        if(at_==s_.size())fail("expected number");
        if(s_[at_]=='0')++at_;
        else if(s_[at_]>='1'&&s_[at_]<='9'){do{++at_;}while(at_<s_.size()&&ascii_digit(s_[at_]));}
        else fail("invalid number");
        bool real=false;
        if(at_<s_.size()&&s_[at_]=='.'){real=true;++at_;if(at_==s_.size()||!ascii_digit(s_[at_]))fail("expected fraction digits");while(at_<s_.size()&&ascii_digit(s_[at_]))++at_;}
        if(at_<s_.size()&&(s_[at_]=='e'||s_[at_]=='E')){
            real=true;++at_;if(at_<s_.size()&&(s_[at_]=='+'||s_[at_]=='-'))++at_;
            if(at_==s_.size()||!ascii_digit(s_[at_]))fail("expected exponent digits");
            while(at_<s_.size()&&ascii_digit(s_[at_]))++at_;
        }
        auto first=s_.data()+begin,last=s_.data()+at_;
        if(real){double n=0;auto res=std::from_chars(first,last,n,std::chars_format::general);
            if(res.ec!=std::errc{}||res.ptr!=last||!std::isfinite(n))fail("JSON Float outside supported range");
            return Value(n);}
        if(last-first>20000)throw Error("JSON Integer exceeds bit limit","RangeError");
        return parse_integer(std::string_view(first,static_cast<std::size_t>(last-first)),ctx_.limits().max_integer_bits);
    }
    Value value(){
        ctx_.tick();ws();if(at_==s_.size())fail("unexpected end of JSON");
        if(s_[at_]=='"')return Value::string(string());
        if(s_[at_]=='-'||ascii_digit(s_[at_]))return number();
        if(s_.substr(at_,4)=="null"){at_+=4;return {};}
        if(s_.substr(at_,4)=="true"){at_+=4;return Value(true);}
        if(s_.substr(at_,5)=="false"){at_+=5;return Value(false);}
        if(++depth_>max_depth_)throw Error("JSON nesting too deep","JSON::NestingError");
        Guard guard{depth_};
        if(take('[')){
            Value::Array items;
            if(!take(']')){do{if(items.size()>=ctx_.limits().max_collection)fail("JSON collection limit");items.push_back(value());}while(take(','));need(']');}
            return Value::array(std::move(items));
        }
        if(take('{')){
            auto h=Value::hash();
            std::map<std::string,std::size_t,std::less<>> indices;
            if(!take('}')){do{
                auto key=string();need(':');auto v=value();
                auto it=indices.find(key);
                if(it==indices.end()){
                    if(h.hash_items().size()>=ctx_.limits().max_collection)fail("JSON collection limit");
                    indices.emplace(key,h.hash_items().size());
                    auto k=symbols_?Value::symbol(std::move(key)):Value::string(std::move(key));
                    k.freeze();
                    h.hash_items().emplace_back(std::move(k),std::move(v));
                }else h.hash_items()[it->second].second=std::move(v);
            }while(take(','));need('}');}return h;
        }
        fail("unexpected JSON token");
    }
public:
    JsonReader(NativeContext& ctx,std::string_view s,bool symbols=false,std::size_t maxdepth=100)
        :ctx_(ctx),s_(s),max_depth_(std::min(maxdepth,ctx.limits().max_depth)),symbols_(symbols){check_size(s.size());}
    Value read(){auto v=value();ws();if(at_!=s_.size())fail("trailing JSON data");return v;}
};
inline std::string json_quote(std::string_view s){
    if(!valid_utf8(s))throw Error("invalid UTF-8 string","JSON::GeneratorError");
    std::string out="\"";
    constexpr char hex[]="0123456789abcdef";
    for(unsigned char c:s){
        switch(c){case '"':out+="\\\"";break;case '\\':out+="\\\\";break;case '\n':out+="\\n";break;
        case '\r':out+="\\r";break;case '\t':out+="\\t";break;case '\b':out+="\\b";break;case '\f':out+="\\f";break;
        default:if(c<32){out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}else out+=char(c);}
    }
    out+='"';return out;
}
inline void json_add(NativeContext& ctx,const Value& v,std::string& out,std::set<const Object*>& stack,
                     std::size_t depth,bool pretty=false){
    ctx.tick();if(depth>std::min<std::size_t>(100,ctx.limits().max_depth))throw Error("JSON nesting too deep","JSON::NestingError");
    if(v.is_nil())out+="null";
    else if(v.is_bool())out+=v.truthy()?"true":"false";
    else if(v.is_int())out+=v.as_bigint().to_string();
    else if(v.is_float()){
        if(!std::isfinite(v.as_double()))throw Error("non-finite JSON number","JSON::GeneratorError");
        out+=v.to_s();
    }else if(v.is_string()||v.is_symbol())out+=json_quote(v.as_string());
    else if(v.is_array()||v.is_hash()){
        auto o=v.ptr();
        if(!stack.insert(o.get()).second)throw Error("circular JSON structure","JSON::NestingError");
        bool array=v.is_array();std::size_t count=0;
        out+=array?'[':'{';
        auto sep=[&](){if(count++)out+=',';if(pretty){out+='\n';out.append((depth+1)*2,' ');}};
        if(array){for(auto const& item:v.array_items()){sep();json_add(ctx,item,out,stack,depth+1,pretty);}}
        else {for(auto const& [k,item]:v.hash_items()){sep();out+=json_quote(k.to_s());out+=pretty?": ":":";json_add(ctx,item,out,stack,depth+1,pretty);}}
        if(pretty&&count){out+='\n';out.append(depth*2,' ');}
        out+=array?']':'}';stack.erase(o.get());
    }else out+=json_quote(v.to_s());
    check_size(out.size());
}
inline std::string json_generate(NativeContext& ctx,const Value& value,bool pretty=false){
    std::set<const Object*> stack;std::string out;json_add(ctx,value,out,stack,0,pretty);return out;
}
}
#endif
