#include <shiba30/frontend_typed_asdl.hpp>
#if !defined(SHIBA30_ENABLE_EXTERNAL_PARSERS) || SHIBA30_ENABLE_EXTERNAL_PARSERS
#include "../../Providers/provider_internal.hpp"
#include <shiba30_semantic.h>
#include <shiba30_policy.h>
#include <asdl/schema.hpp>
#include <cerrno>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <unistd.h>

namespace shiba30::frontend {
namespace {
using detail::require;
struct field {
    std::string name,type;
    char qualifier{};
};
struct shape {
    std::string type,tag;
    std::vector<field> fields;
};
const std::set<std::string> primitives{"string","identifier","int","uint","bool","real","size","usize"};
bool sequence(const field& f){return f.qualifier=='*'||f.qualifier=='+';}
bool cardinality(const field& f,std::size_t n){
    if(f.qualifier=='?')return n<=1;
    if(f.qualifier=='*')return true;
    if(f.qualifier=='+')return n>0;
    return n==1;
}
std::string wrapper(std::string_view kind,std::string_view field_name){
    return "field."+std::string(kind)+"."+std::string(field_name);
}
std::string read_schema(const std::string& path){
    require(!path.empty()&&!detail::has_nul(path),"invalid ASDL schema path");
    std::ifstream in(path,std::ios::binary);
    require(static_cast<bool>(in),"could not open ASDL schema");
    std::string out;char buffer[4096];
    while(in.read(buffer,sizeof buffer)||in.gcount()){
        auto n=static_cast<std::size_t>(in.gcount());
        require(n<=(1u<<20)-out.size(),"ASDL schema size limit");out.append(buffer,n);
    }
    require(!in.bad()&&!detail::has_nul(out),"invalid ASDL schema bytes");
    return out;
}
/* Immutable snapshot of the validated schema. The temporary file is private
   and unlinked on completion; actual asdl-run sees exactly those bytes. */
class schema_file {
    std::string path_;
public:
    explicit schema_file(std::string_view source){
        std::string pattern=(std::filesystem::temp_directory_path()/"shiba-asdl-XXXXXX").string();
        std::vector<char> bytes(pattern.begin(),pattern.end());bytes.push_back('\0');
        const auto fd=mkstemp(bytes.data());
        if(fd<0)throw std::runtime_error("could not create private ASDL schema");
        path_=bytes.data();
        bool success=true;
        while(!source.empty()){
            auto n=write(fd,source.data(),source.size());
            if(n<0&&errno==EINTR)continue;
            if(n<=0){success=false;break;}
            source.remove_prefix(static_cast<std::size_t>(n));
        }
        if(close(fd)!=0)success=false;
        if(!success){unlink(path_.c_str());throw std::runtime_error("could not write ASDL schema");}
    }
    ~schema_file(){unlink(path_.c_str());}
    schema_file(const schema_file&)=delete;
    schema_file& operator=(const schema_file&)=delete;
    const std::string& path()const{return path_;}
};
/* No raw source bytes are interpolated as Lua syntax. Decimal escapes are
   always three digits, so subsequent bytes cannot change escape meaning. */
std::string quote(std::string_view input){
    std::string out="\"";
    for(unsigned char c:input){
        out+='\\';out+=char('0'+c/100);out+=char('0'+(c/10)%10);out+=char('0'+c%10);
    }
    out+='"';return out;
}
template<class T> T numeric(std::string_view text){
    T value{};
    auto [p,e]=std::from_chars(text.data(),text.data()+text.size(),value);
    require(!text.empty()&&e==std::errc{}&&p==text.data()+text.size(),"invalid ASDL primitive value");
    if constexpr(std::is_floating_point_v<T>)require(std::isfinite(value),"nonfinite ASDL real");
    return value;
}
std::string lua_primitive(std::string_view kind,std::string_view text){
    if(kind=="string"){require(detail::valid_utf8(text),"invalid ASDL string");return quote(text);}
    if(kind=="identifier"){
        require(!text.empty()&&(detail::ascii_letter(text.front())||text.front()=='_')&&
                std::all_of(text.begin(),text.end(),[](char c){return detail::ascii_letter(c)||
                    detail::ascii_digit(c)||c=='_';}),"invalid ASDL identifier");
        return quote(text);
    }
    if(kind=="bool"){require(text=="true"||text=="false","invalid ASDL bool");return std::string(text);}
    if(kind=="int"||kind=="size"||kind=="uint"||kind=="usize"){
        // The ASDL native Lua runtime uses signed lua_Integer even for uint.
        const auto value=numeric<std::int64_t>(text);
        if(kind=="uint"||kind=="usize")require(value>=0,"unsigned ASDL primitive is negative");
        if(value==std::numeric_limits<std::int64_t>::min())return "(-9223372036854775807-1)";
        return std::to_string(value);
    }
    if(kind=="real"){
        // Real values in the actual ASDL runtime have binary64 semantics.
        const auto value=numeric<double>(text);
        char buffer[128];
        const auto [p,e]=std::to_chars(buffer,buffer+sizeof buffer,value,
            std::chars_format::general,std::numeric_limits<double>::max_digits10);
        require(e==std::errc{},"could not represent ASDL real");
        std::string out(buffer,p);
        if(out.find_first_of(".eE")==out.npos)out+=".0";
        return out;
    }
    throw std::invalid_argument("unsupported ASDL primitive");
}
std::size_t number(std::string_view text){return numeric<std::size_t>(text);}
int hex_digit(char c){
    if(c>='0'&&c<='9')return c-'0';
    if(c>='a'&&c<='f')return c-'a'+10;
    if(c>='A'&&c<='F')return c-'A'+10;
    return -1;
}
std::string hex_text(std::string_view s){
    require(!s.empty()&&s.size()%2==0,"invalid ASDL type encoding");
    std::string out;out.reserve(s.size()/2);
    for(std::size_t i=0;i<s.size();i+=2){
        auto a=hex_digit(s[i]),b=hex_digit(s[i+1]);
        require(a>=0&&b>=0,"invalid ASDL type hex");out+=char((a<<4)|b);
    }
    require(!detail::has_nul(out)&&detail::valid_utf8(out),"invalid ASDL type text");
    return out;
}
std::string_view line(std::string_view& bytes){
    const auto n=bytes.find('\n');require(n!=bytes.npos,"unterminated ASDL response");
    auto result=bytes.substr(0,n);bytes.remove_prefix(n+1);return result;
}
struct snapshot {
    std::map<sh_id,detail::node> all;
    std::set<sh_id> structural;
    std::string program;
};
struct adapter {
    asdl_typed_options options;
    std::string schema_text;
    std::map<std::string,shape> shapes;
    adapter(asdl_typed_options opt):options(std::move(opt)),schema_text(read_schema(options.schema_path)){
        detail::check_limits(options.limits);
        require(!options.executable.empty()&&!detail::has_nul(options.executable)&&
                !detail::has_nul(options.stdlib)&&!options.script.empty()&&
                !detail::has_nul(options.script)&&options.script.size()<=options.limits.input_bytes,
                "invalid typed ASDL provider options");
        auto schema=asdl::parse(schema_text,"<typed-asdl>");
        require(schema.imports.empty()&&schema.generics.empty()&&schema.logistics.empty()&&
                !schema.prologue&&!schema.epilogue,
                "typed ASDL adapter requires a self-contained, nonexecutable schema");
        asdl::validate(schema);
        require(schema.types.count(options.root_type),"typed ASDL root must be a defined type");
        for(const auto& d:schema.definitions){
            auto add=[&](std::string kind,std::string tag,const std::vector<asdl::Field>& fs){
                shape s{d.name,std::move(tag),{}};
                require(detail::kind_name(kind)&&!primitives.count(kind),"invalid ASDL node kind");
                auto field_from=[&](const asdl::Field& f){
                    require(!f.unnamed&&f.refinement.empty()&&!f.executable_refinement&&
                            (primitives.count(f.type)||schema.types.count(f.type)),
                            "unsupported typed ASDL field "+f.name);
                    require(detail::kind_name(wrapper(kind,f.name)),"invalid ASDL wrapper name");
                    s.fields.push_back({f.name,f.type,f.qualifier});
                };
                for(const auto& f:fs)field_from(f);
                for(const auto& f:d.attributes)field_from(f);
                require(shapes.emplace(std::move(kind),std::move(s)).second,"ASDL node kind collision");
            };
            if(d.kind==asdl::DefinitionKind::product)add(d.name,"",d.fields);
            else for(const auto& c:d.constructors)add(c.name,c.name,c.fields);
        }
    }
    snapshot capture(const sh_context* c)const{
        require(sh_scripts_allowed(c)&&sh_policy_allows(c,SH_ALLOW_EXTERNAL),
                "typed ASDL script or external provider disabled by policy");
        std::string error;
        if(!validate_asdl(c,schema_text,options.root_type,error))throw std::runtime_error(error);
        std::size_t source_size{};
        (void)sh_source(c,&source_size);
        require(source_size<=options.limits.input_bytes,"ASDL source exceeds input limit");
        snapshot snap;
        snap.program="local _nodes, _original = {}, {}\n";
        // Construct data after child nodes, never with an unbounded generated
        // nesting of Lua source. The program itself is byte-limited.
        auto append=[&](std::string text){
            require(text.size()<=options.limits.input_bytes-snap.program.size(),"ASDL driver input limit");
            snap.program+=text;
        };
        auto get=[&](sh_id id){
            sh_node node{};
            require(sh_get(c,SH_AST,id,&node)&&node.kind&&node.text,"invalid ASDL input node");
            detail::node n{node.kind,node.text,node.begin,node.end,{}};
            if(node.count)n.children.assign(node.children,node.children+node.count);
            require(snap.all.size()<options.limits.nodes&&snap.all.emplace(id,n).second,
                    "ASDL input node or sharing limit");
            return n;
        };
        auto loc=[](sh_id id,const detail::node& n){
            return "{origin="+std::to_string(id)+",b="+std::to_string(n.begin)+",e="+std::to_string(n.end)+"}";
        };
        std::function<std::string(sh_id,const std::string&,std::size_t)> visit;
        visit=[&](sh_id id,const std::string& expected,std::size_t depth)->std::string{
            require(depth<=options.limits.depth,"ASDL input depth limit");
            auto n=get(id);
            if(primitives.count(expected))return lua_primitive(expected,n.text);
            const auto& shape=shapes.at(n.kind);
            require(shape.type==expected&&n.text.empty(),"ASDL structural nodes must have empty text");
            snap.structural.insert(id);
            std::string constructor="{",metadata="{";
            for(std::size_t i=0;i<shape.fields.size();++i){
                const auto& field=shape.fields[i];const auto wrapper_id=n.children[i];auto w=get(wrapper_id);
                require(w.text.empty(),"ASDL field wrappers must have empty text");
                auto key="["+quote(field.name)+"]=";
                constructor+=key;
                metadata+=key+"{id="+std::to_string(wrapper_id)+",b="+std::to_string(w.begin)+
                          ",e="+std::to_string(w.end)+",items={";
                if(sequence(field))constructor+="{";
                for(std::size_t j=0;j<w.children.size();++j){
                    auto child=static_cast<sh_id>(w.children[j]);
                    auto expr=visit(child,field.type,depth+1);
                    constructor+=expr;
                    const auto& child_node=snap.all.at(child);
                    metadata+="{id="+std::to_string(child)+",b="+std::to_string(child_node.begin)+
                              ",e="+std::to_string(child_node.end);
                    if(primitives.count(field.type))
                        metadata+=",value="+expr+",text="+quote(child_node.text);
                    metadata+="},";
                    if(sequence(field))constructor+=",";
                }
                if(sequence(field))constructor+="}";
                else if(w.children.empty())constructor+="nil";
                constructor+=",";
                metadata+="}},";
                require(constructor.size()<=options.limits.input_bytes&&
                        metadata.size()<=options.limits.input_bytes,"ASDL driver field limit");
            }
            constructor+="}";metadata+="}";
            auto target="_nodes["+std::to_string(id+1)+"]";
            append(target+"=asdl.make("+quote(shape.type)+","+
                   (shape.tag.empty()?"nil":quote(shape.tag))+","+constructor+","+loc(id,n)+")\n");
            append("_original["+std::to_string(id)+"]={kind="+quote(n.kind)+
                   ",b="+std::to_string(n.begin)+",e="+std::to_string(n.end)+",fields="+metadata+"}\n");
            return target;
        };
        auto root=visit(sh_root(c,SH_AST),options.root_type,1);
        append("local _root="+root+"\n");
        append("local _config=(function()\n"+options.script+
            "\nend)()\nlocal _T=asdl.lib.require('std.typed_ast')\n"
            "local _checked=assert(_config.model):check(_root)\n"
            "local function _hex(x) return (x:gsub('.',function(c) return string.format('%02x',c:byte()) end)) end\n");
        return snap;
    }
    std::string run(std::string_view script)const{
        schema_file file(schema_text);
        std::vector<std::string> argv{options.executable};
        if(!options.stdlib.empty()){argv.push_back("--stdlib");argv.push_back(options.stdlib);}
        argv.push_back("--");argv.push_back(file.path());argv.push_back("-");
        return detail::run_provider_process(argv,script,options.limits);
    }
    void append(snapshot& s,std::string_view code)const{
        require(code.size()<=options.limits.input_bytes-s.program.size(),"ASDL driver input limit");
        s.program.append(code);
    }
    sh_semantic_state analyze(sh_context* ctx)const{
        auto input=capture(ctx);
        append(input,R"lua(
print("SHIBA30-ASDL-TYPES/1")
for _,entry in ipairs(_checked:entries()) do
  local location=assert(asdl.location(entry.node))
  print(location.origin .. "\t" .. _hex(_T.Spelling(entry.type)))
end
)lua");
        auto response=run(input.program);
        std::string_view bytes=response;
        require(line(bytes)=="SHIBA30-ASDL-TYPES/1","unknown ASDL semantic response");
        std::map<sh_id,std::string> types;
        while(!bytes.empty()){
            auto entry=line(bytes);auto tab=entry.find('\t');require(tab!=entry.npos,"invalid ASDL type record");
            auto id=number(entry.substr(0,tab));
            require(id<SH_NONE&&input.structural.count(static_cast<sh_id>(id)),"ASDL type references unknown node");
            auto spelling=hex_text(entry.substr(tab+1));require(spelling.size()<=4096,"ASDL type length limit");
            require(types.emplace(static_cast<sh_id>(id),std::move(spelling)).second,"duplicate ASDL type record");
        }
        require(types.size()==input.structural.size(),"ASDL semantic provider missing type facts");
        for(const auto& [id,spelling]:types){
            sh_semantic_type type{spelling.c_str(),0,0,0,0,0};
            require(sh_semantic_publish_type(ctx,id,&type)!=0,"could not publish ASDL semantic type");
        }
        return SH_SEMANTIC_CHECKED;
    }
    void check_projected(const detail::tree& t)const{
        struct expected {std::size_t id;std::string type;};
        std::vector<expected> work{{t.size()-1,options.root_type}};
        while(!work.empty()){
            auto v=std::move(work.back());work.pop_back();
            const auto& n=t.at(v.id);
            if(primitives.count(v.type)){
                require(n.kind==v.type&&n.children.empty(),"ASDL projected primitive kind mismatch");
                (void)lua_primitive(v.type,n.text);
                continue;
            }
            auto s=shapes.find(n.kind);
            require(s!=shapes.end()&&s->second.type==v.type&&n.text.empty()&&
                    n.children.size()==s->second.fields.size(),"ASDL projected structural shape mismatch");
            for(std::size_t i=0;i<n.children.size();++i){
                const auto& f=s->second.fields[i];const auto& w=t.at(n.children[i]);
                require(w.kind==wrapper(n.kind,f.name)&&w.text.empty()&&
                        cardinality(f,w.children.size()),"ASDL projected field mismatch");
                for(auto child:w.children)work.push_back({child,f.type});
            }
        }
    }
    void transform(sh_context* ctx)const{
        auto input=capture(ctx);
        append(input,R"lua(
local _after=_T.Transform(_checked,assert(_config.transform,"ASDL transform callback required"))
local _records, _origins = {}, {}
local function _record(kind,b,e,text,children,origin)
  local ids={}
  for i,c in ipairs(children) do ids[i]=c end
  local id=#_records
  local encoded=text=='' and '-' or _hex(text)
  _records[id+1]={'N',kind,b,e,encoded,#ids==0 and '-' or table.concat(ids,',')}
  _origins[id+1]=origin
  return id,b,e
end
local function _project(n,depth)
  assert(depth<=256,"ASDL projection depth exceeded")
  local l=assert(asdl.location(n),"generated ASDL node requires an input origin")
  local original=assert(_original[l.origin],"unknown ASDL node origin")
  assert(l.b==original.b and l.e==original.e,"modified ASDL origin span")
  local kind=asdl.tag(n) or asdl.type(n)
  local children={}
  local b,e=l.b,l.e
  for _,f in ipairs(asdl.fields(n)) do
    local old=original.kind==kind and original.fields[f.name] or nil
    local values={}
    if f.cardinality=='*' or f.cardinality=='+' then values=f.value
    elseif f.value~=nil then values={f.value} end
    local kids={}
    local wb,we,wo
    if old then wb,we,wo=old.b,old.e,old.id
    else wb,we,wo=l.b,l.e,l.origin end
    for i,value in ipairs(values) do
      local child,cb,ce
      if asdl.isnode(value) then child,cb,ce=_project(value,depth+1)
      else
        local prior=old and old.items[i]
        local spelling=tostring(value)
        if f.type=='real' then spelling=string.format('%.17g',value) end
        local pb,pe,po=l.b,l.e,l.origin
        if prior and prior.text~=nil and prior.value==value then
          spelling=prior.text;pb,pe,po=prior.b,prior.e,prior.id
        end
        child,cb,ce=_record(f.type,pb,pe,spelling,{},po)
      end
      kids[#kids+1]=child;wb=math.min(wb,cb);we=math.max(we,ce)
    end
    local wid;wid,wb,we=_record('field.'..kind..'.'..f.name,wb,we,'',kids,wo)
    children[#children+1]=wid;b=math.min(b,wb);e=math.max(e,we)
  end
  return _record(kind,b,e,'',children,l.origin)
end
local _root_id=_project(_after:root(),1)
print("SHIBA30-TREE/1")
print("AST")
for _,r in ipairs(_records) do print(table.concat(r,"\t")) end
print("R\t".._root_id)
print("ORIGINS")
for _,id in ipairs(_origins) do print(id) end
)lua");
        auto response=run(input.program);
        auto delimiter=response.find("\nORIGINS\n");
        require(delimiter!=response.npos,"ASDL transform omitted origins");
        auto parsed=detail::decode_provider_tree(std::string_view(response).substr(0,delimiter+1),options.limits);
        require(parsed.cst.empty(),"ASDL transform must not replace the CST");
        std::size_t source_size=0;(void)sh_source(ctx,&source_size);
        detail::validate_tree(parsed.ast,source_size,options.limits);
        check_projected(parsed.ast);
        std::string_view origins(response);origins.remove_prefix(delimiter+9);
        std::vector<sh_id> origin_ids;
        while(!origins.empty()){
            auto id=number(line(origins));require(id<SH_NONE&&input.all.count(static_cast<sh_id>(id)),
                    "unknown ASDL transformed origin");
            require(origin_ids.size()<parsed.ast.size(),"too many ASDL origin records");
            const auto& old=input.all.at(static_cast<sh_id>(id));const auto& n=parsed.ast[origin_ids.size()];
            require(n.begin<=old.begin&&old.end<=n.end,"ASDL projection lost origin span");
            origin_ids.push_back(static_cast<sh_id>(id));
        }
        require(origin_ids.size()==parsed.ast.size(),"ASDL origin count mismatch");
        std::vector<asdl_origin> map;map.reserve(parsed.ast.size());
        for(std::size_t i=0;i<parsed.ast.size();++i){
            const auto& n=parsed.ast[i];std::vector<sh_id> children;
            for(auto child:n.children)children.push_back(map[child].new_id);
            sh_node node{n.kind.c_str(),n.text.c_str(),n.begin,n.end,children.data(),children.size()};
            auto id=sh_add(ctx,SH_AST,&node);require(id!=SH_NONE,"could not publish transformed ASDL node");
            map.push_back({id,origin_ids[i]});
        }
        require(sh_set_root(ctx,SH_AST,map.back().new_id)!=0,"could not publish transformed ASDL root");
        if(options.on_transformed)options.on_transformed(map);
    }
    static sh_semantic_state semantic_callback(sh_context* c,void* user)noexcept{
        try{return static_cast<const adapter*>(user)->analyze(c);}
        catch(const std::exception& e){
            (void)sh_semantic_emit(c,sh_root(c,SH_AST),"shiba.asdl.typed",e.what(),0);return SH_SEMANTIC_INVALID;
        }catch(...){(void)sh_fail(c,"typed ASDL semantic provider failed");return SH_SEMANTIC_INVALID;}
    }
    static int transform_callback(sh_context* c,void* user)noexcept{
        try{static_cast<const adapter*>(user)->transform(c);return 1;}
        catch(const std::exception& e){return sh_fail(c,e.what());}
        catch(...){return sh_fail(c,"typed ASDL transform failed");}
    }
};
}
provider_install asdl_typed_model(std::string name,asdl_typed_options options){
    detail::check_name(name);
    auto self=std::make_shared<adapter>(std::move(options));
    return [self,name=std::move(name)](sh_context* c)->int{
        if(!sh_policy_allows(c,SH_ALLOW_EXTERNAL|SH_ALLOW_SCRIPTS))
            return sh_fail(c,"typed ASDL external provider disabled by policy");
        return sh_semantic_register(c,name.c_str(),adapter::semantic_callback,self.get())&&
               sh_semantic_select(c,name.c_str());
    };
}
provider_install asdl_transform(asdl_typed_options options,sh_phase phase){
    require(phase==SH_DESUGAR||phase==SH_TRANSFORM,"ASDL transforms require a desugar or transform stage");
    auto self=std::make_shared<adapter>(std::move(options));
    return [self,phase](sh_context* c){
        if(!sh_policy_allows(c,SH_ALLOW_EXTERNAL|SH_ALLOW_SCRIPTS))
            return sh_fail(c,"typed ASDL external provider disabled by policy");
        return sh_add_pass(c,phase,adapter::transform_callback,self.get());
    };
}
}
#else
#include <stdexcept>
namespace shiba30::frontend {
provider_install asdl_typed_model(std::string,asdl_typed_options){
    throw std::runtime_error("typed ASDL requires SHIBA30_ENABLE_EXTERNAL_PARSERS");
}
provider_install asdl_transform(asdl_typed_options,sh_phase){
    throw std::runtime_error("typed ASDL requires SHIBA30_ENABLE_EXTERNAL_PARSERS");
}
}
#endif
