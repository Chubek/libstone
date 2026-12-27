#pragma once
#include <shiba30.h>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace shiba30::frontend {
struct token_macro_limits {
    std::size_t depth=32, calls=10000, output=8u*1024u*1024u;
};
struct token_invocation {
    std::string_view name, body;
    char opener{};
    // Offsets are relative to the input of this expansion pass. For generated
    // nested input, has_original is false.
    std::size_t begin{}, end{};
    bool has_original{};
};
class token_macro_context {
    std::set<std::string> used_;
    std::size_t next_{};
public:
    void reserve(std::string name) { used_.insert(std::move(name)); }
    std::string gensym(std::string_view prefix="tmp") {
        std::string clean;
        for(unsigned char c:prefix)
            clean += ((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_')?char(c):'_';
        if(clean.empty())clean="tmp";
        for(;;) {
            auto name="__shiba_"+clean+"_"+std::to_string(next_++);
            if(used_.insert(name).second)return name;
        }
    }
};
class token_macros {
public:
    using expansion=std::function<std::string(const token_invocation&,token_macro_context&)>;
    struct mapping { std::size_t begin,end,original; };
    struct prepared { std::string text; std::vector<mapping> maps; };
private:
    std::map<std::string,expansion,std::less<>> handlers_;
    token_macro_limits limits_;
    static bool first(char c) {
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='_';
    }
    static bool rest(char c) { return first(c)||(c>='0'&&c<='9'); }
    static bool digit(char c) { return c>='0'&&c<='9'; }
    static bool ws(char c) {return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f'||c=='\v';}
    static char closing(char c) {return c=='('?')':c=='['?']':c=='{'?'}':0;}
    // C-like quoted tokens and comments are opaque to macro recognition.
    static std::size_t opaque(std::string_view s,std::size_t i) {
        if(s[i]=='"'||s[i]=='\'') {
            char q=s[i++];
            while(i<s.size()) {
                char c=s[i++];
                if(c=='\\') {if(i<s.size())++i;}
                else if(c==q)return i;
            }
            throw std::runtime_error("unterminated quoted token in macro input");
        }
        if(s.substr(i,2)=="//") {auto p=s.find('\n',i+2);return p==s.npos?s.size():p;}
        if(s.substr(i,2)=="/*") {auto p=s.find("*/",i+2);if(p==s.npos)throw std::runtime_error("unterminated macro comment");return p+2;}
        return i;
    }
    std::size_t group(std::string_view s,std::size_t i) const {
        std::vector<char> stack{closing(s[i])};
        for(++i;i<s.size();) {
            auto after=opaque(s,i);
            if(after!=i){i=after;continue;}
            if(char c=closing(s[i])) {
                stack.push_back(c);
                if(stack.size()>limits_.depth*8)throw std::runtime_error("token tree nesting limit");
            } else if(s[i]==')'||s[i]==']'||s[i]=='}') {
                if(stack.empty()||stack.back()!=s[i])throw std::runtime_error("mismatched token-tree delimiter");
                stack.pop_back();
                if(stack.empty())return i;
            }
            ++i;
        }
        throw std::runtime_error("unterminated macro token tree");
    }
    void append(prepared &out,std::string_view bytes,bool original,std::size_t from)const {
        if(bytes.size()>limits_.output-out.text.size())throw std::runtime_error("macro expansion byte limit");
        if(bytes.empty())return;
        auto at=out.text.size();out.text.append(bytes);
        if(original) {
            if(!out.maps.empty()&&out.maps.back().end==at&&
               out.maps.back().original+at-out.maps.back().begin==from)out.maps.back().end=out.text.size();
            else out.maps.push_back({at,out.text.size(),from});
        }
    }
    void scan(std::string_view s,prepared &out,token_macro_context& ctx,std::size_t depth,
              std::size_t &calls,bool original)const {
        if(depth>limits_.depth)throw std::runtime_error("macro expansion depth limit");
        std::size_t i=0,copy=0;
        while(i<s.size()) {
            auto after=opaque(s,i);
            if(after!=i){i=after;continue;}
            // A preprocessing number is one token, even when it contains
            // identifier characters (e.g. 123dup or 1e+dup).
            if(digit(s[i]) || (s[i]=='.' && i+1<s.size() && digit(s[i+1]))) {
                ++i;
                while(i<s.size()) {
                    if(rest(s[i]) || s[i]=='.' ||
                       (s[i]=='\'' && i+1<s.size() && rest(s[i+1])) ||
                       ((s[i]=='+' || s[i]=='-') && i &&
                        (s[i-1]=='e'||s[i-1]=='E'||s[i-1]=='p'||s[i-1]=='P'))) ++i;
                    else break;
                }
                continue;
            }
            if(!first(s[i])){++i;continue;}
            auto begin=i++;
            while(i<s.size()&&rest(s[i]))++i;
            auto name=s.substr(begin,i-begin);
            auto it=handlers_.find(name);
            if(it==handlers_.end())continue;
            std::size_t bang=i;
            while(bang<s.size()&&ws(s[bang]))++bang;
            if(bang==s.size()||s[bang]!='!')continue;
            std::size_t open=bang+1;
            while(open<s.size()&&ws(s[open]))++open;
            if(open==s.size()||!closing(s[open]))throw std::runtime_error("macro "+std::string(name)+" requires a delimited token tree");
            auto end=group(s,open);
            append(out,s.substr(copy,begin-copy),original,copy);
            if(++calls>limits_.calls)throw std::runtime_error("macro expansion call limit");
            auto result=it->second({name,s.substr(open+1,end-open-1),s[open],begin,end+1,original},ctx);
            if(result.size()>limits_.output)throw std::runtime_error("macro replacement byte limit");
            scan(result,out,ctx,depth+1,calls,false);
            i=end+1;copy=i;
        }
        append(out,s.substr(copy),original,copy);
    }
    static int trampoline(sh_context *c,const sh_request *req,void *user) noexcept {
        try {
            auto &macros=*static_cast<const token_macros*>(user);
            auto output=macros.prepare(std::string_view(static_cast<const char*>(req->data),req->size));
            for(auto &m:output.maps)
                if(!sh_prepare_map(c,m.begin,m.end,m.original))return 0;
            return req->write(req->writer,output.text.data(),output.text.size());
        }catch(const std::exception&e){return sh_fail(c,e.what());}
        catch(...){return sh_fail(c,"token macro callback failed");}
    }
public:
    explicit token_macros(token_macro_limits lim={}):limits_(lim) {
        if(!limits_.depth||limits_.depth>128||!limits_.calls||limits_.calls>1000000||
           !limits_.output||limits_.output>(64u<<20))throw std::invalid_argument("invalid macro limits");
    }
    void add(std::string name,expansion fn) {
        if(name.empty()||!first(name[0])||!std::all_of(name.begin(),name.end(),rest)||!fn)
            throw std::invalid_argument("invalid token macro");
        if(!handlers_.emplace(std::move(name),std::move(fn)).second)throw std::invalid_argument("duplicate token macro");
    }
    // This object must outlive the context. A profile registers a shared
    // instance using service::install_scoped and lifetime::hold.
    bool install(sh_context *c,const char *name="token-macros") {
        return sh_register(c,SH_PREPARE,name,trampoline,this)&&sh_set_preparer(c,name);
    }
    prepared prepare(std::string_view s)const {
        token_macro_context ctx;
        // Reserve all original ASCII identifiers, even in comments/literals:
        // conservative collision avoidance for generated names.
        for(std::size_t i=0;i<s.size();) {
            if(!first(s[i])){++i;continue;}
            auto begin=i++;
            while(i<s.size()&&rest(s[i]))++i;
            ctx.reserve(std::string(s.substr(begin,i-begin)));
        }
        prepared out;std::size_t calls=0;
        scan(s,out,ctx,0,calls,true);
        return out;
    }
};
} // namespace shiba30::frontend
