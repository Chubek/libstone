#include "../../providers/provider_internal.hpp"
#include <asdl/schema.hpp>
#include <cmath>
#include <map>
#include <set>

namespace shiba30::frontend {
namespace {
using detail::require;
struct shape_field {
    std::string kind,type;
    std::size_t min,max;
};
struct shape {
    std::string type;
    std::vector<shape_field> fields;
};
const std::set<std::string> primitives{"string","identifier","int","uint","bool","real","size","usize"};
template<class T> bool numeric(std::string_view s) {
    if(s.empty())return false;
    T v{};
    auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),v);
    if(p!=s.data()+s.size()||e!=std::errc{})return false;
    if constexpr(std::is_floating_point_v<T>)return std::isfinite(v);
    return true;
}
bool primitive(std::string_view kind,std::string_view value) {
    if(kind=="string")return detail::valid_utf8(value);
    if(kind=="identifier")return !value.empty()&&
        (detail::ascii_letter(value.front())||value.front()=='_')&&
        std::all_of(value.begin(),value.end(),[](unsigned char c){
            return detail::ascii_letter(c)||detail::ascii_digit(c)||c=='_';
        });
    if(kind=="bool")return value=="true"||value=="false";
    if(kind=="int")return numeric<std::intmax_t>(value);
    if(kind=="uint")return numeric<std::uintmax_t>(value);
    if(kind=="size")return numeric<std::ptrdiff_t>(value);
    if(kind=="usize")return numeric<std::size_t>(value);
    if(kind=="real")return numeric<long double>(value);
    return false;
}
struct contract {
    std::string root;
    std::map<std::string,shape> shapes;
    std::map<std::string,std::pair<std::size_t,std::size_t>> wrappers;
    contract(std::string_view source,std::string_view root_type):root(root_type) {
        require(source.size() <= (1u<<20)&&!detail::has_nul(source),"invalid ASDL input size");
        auto schema=asdl::parse(source,"<shiba30-asdl>");
        require(schema.imports.empty()&&schema.generics.empty()&&schema.logistics.empty()&&
                !schema.prologue&&!schema.epilogue,
                "ASDL adapter requires a self-contained, nonexecutable schema");
        asdl::validate(schema);
        require(schema.types.count(root)||primitives.count(root),"unknown ASDL root type");
        for(const auto &def:schema.definitions) {
            auto add=[&](const std::string &kind,const std::vector<asdl::Field> &fs) {
                require(detail::kind_name(kind)&&!primitives.count(kind),"invalid ASDL constructor kind");
                shape s{def.name,{}};
                auto field=[&](const asdl::Field &f){
                    require(!f.unnamed&&f.refinement.empty()&&!f.executable_refinement,
                            "ASDL adapter requires named, unrefined fields");
                    require(schema.types.count(f.type)||primitives.count(f.type),
                            "unsupported ASDL field type: "+f.type);
                    auto name="field."+kind+"."+f.name;
                    require(detail::kind_name(name),"invalid ASDL wrapper name");
                    auto minimum=f.qualifier=='?'||f.qualifier=='*'?0u:1u;
                    auto maximum=f.qualifier=='*'||f.qualifier=='+'?std::numeric_limits<std::size_t>::max():1u;
                    require(wrappers.emplace(name,std::make_pair(minimum,maximum)).second,
                        "duplicate ASDL field: "+name);
                    s.fields.push_back({std::move(name),f.type,minimum,maximum});
                };
                for(const auto &f:fs)field(f);
                for(const auto &f:def.attributes)field(f);
                require(shapes.emplace(kind,std::move(s)).second,"duplicate ASDL node kind: "+kind);
            };
            if(def.kind==asdl::DefinitionKind::product)add(def.name,def.fields);
            else for(const auto &c:def.constructors)add(c.name,c.fields);
        }
        for(const auto &[kind,s]:shapes)
            require(!wrappers.count(kind),"ASDL wrapper and node kind collision: "+kind);
    }
    void check(const sh_context *ctx) const {
        require(ctx,"null ASDL context");
        const auto count=sh_count(ctx,SH_AST);
        std::size_t source_size=0;
        sh_source(ctx,&source_size);
        require(count<=1000000,"ASDL tree node limit exceeded");
        std::vector<bool> visited(count);
        auto get=[&](sh_id id,std::size_t lo,std::size_t hi) {
            sh_node n{};
            if(id>=count||visited[id]||!sh_get(ctx,SH_AST,id,&n)||!n.kind||!n.text)
                throw detail::parse_error("ASDL invalid/shared node",lo);
            visited[id]=true;
            if(n.begin<lo||n.begin>n.end||n.end>hi)
                throw detail::parse_error("ASDL node outside enclosing span",lo);
            return n;
        };
        struct work {sh_id id;std::string type;std::size_t lo,hi;};
        std::vector<work> todo{{sh_root(ctx,SH_AST),root,0,source_size}};
        while(!todo.empty()){
            const auto t=std::move(todo.back());todo.pop_back();
            const auto n=get(t.id,t.lo,t.hi);
            auto fail=[&](std::string msg){throw detail::parse_error(std::move(msg),n.begin);};
            if(primitives.count(t.type)){
                if(n.kind!=t.type||n.count!=0||!primitive(t.type,n.text))
                    fail("ASDL expected literal "+t.type);
                continue;
            }
            auto it=shapes.find(n.kind);
            if(it==shapes.end()||it->second.type!=t.type)
                fail("ASDL expected "+t.type+", got "+n.kind);
            const auto &fs=it->second.fields;
            if(n.count!=fs.size())fail("ASDL wrong field count for "+std::string(n.kind));
            for(std::size_t i=0;i<fs.size();++i){
                const auto &f=fs[i];
                auto child=get(n.children[i],n.begin,n.end);
                if(f.kind!=child.kind||child.count<f.min||child.count>f.max)
                    fail("ASDL expected field "+f.kind);
                for(std::size_t j=0;j<child.count;++j)
                    todo.push_back({child.children[j],f.type,child.begin,child.end});
            }
        }
        // Shiba retains replaced/unreachable nodes. Validate the rooted tree,
        // not dead storage; children shared inside the root are rejected.
    }
    static int invoke(sh_context *ctx,void *user) noexcept {
        try {
            static_cast<const contract*>(user)->check(ctx);
            return 1;
        }catch(const detail::parse_error &e){
            try{return detail::report(ctx,"shiba.provider.asdl",e.what(),e.offset);}
            catch(...){return sh_fail(ctx,"ASDL diagnostic failure");}
        }catch(const std::exception &e){
            try{return detail::report(ctx,"shiba.provider.asdl",e.what(),0);}
            catch(...){return sh_fail(ctx,"ASDL diagnostic failure");}
        }catch(...){return sh_fail(ctx,"ASDL validation failed");}
    }
};
}
provider_install asdl_contract(std::string schema_text,std::string root_type) {
    auto schema=std::make_shared<contract>(schema_text,root_type);
    return [schema](sh_context *ctx)->int{
        const sh_diag_descriptor bad{"shiba.provider.asdl","ASDL structural validation failed","schema",nullptr,SH_DIAG_ERROR};
        sh_diag_descriptor found{};
        if(!sh_diag_catalog_find(ctx,bad.code,&found)&&!sh_diag_register(ctx,&bad))return 0;
        for(const auto &kind:primitives)if(!sh_contract(ctx,kind.c_str(),0,0))return 0;
        for(const auto &[kind,bounds]:schema->wrappers)
            if(!sh_contract(ctx,kind.c_str(),bounds.first,bounds.second))return 0;
        for(const auto &[kind,s]:schema->shapes){
            if(!sh_contract(ctx,kind.c_str(),s.fields.size(),s.fields.size()))return 0;
            for(std::size_t i=0;i<s.fields.size();++i)
                if(!sh_contract_child(ctx,kind.c_str(),i,s.fields[i].kind.c_str(),nullptr))return 0;
        }
        return sh_add_pass(ctx,SH_ANALYZE,contract::invoke,schema.get())&&
               sh_add_pass(ctx,SH_TRANSFORM,contract::invoke,schema.get())&&
               sh_add_pass(ctx,SH_ADAPT,contract::invoke,schema.get());
    };
}
bool validate_asdl(const sh_context *ctx,std::string_view schema_text,
                   std::string_view root_type,std::string &error){
    const contract schema(schema_text,root_type);
    try{schema.check(ctx);error.clear();return true;}
    catch(const std::exception &e){error=e.what();return false;}
}
}
