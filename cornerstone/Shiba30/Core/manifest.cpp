#include <shiba30/frontend_manifest.hpp>
#include <shiba30/frontend_providers.hpp>
#include <shiba30/frontend_macros.hpp>
#include <shiba30/frontend_lexer.hpp>
#include <shiba30/frontend_ir.hpp>
#include <shiba30/pascal.hpp>
#include <shiba30/scheme.hpp>
#include <shiba30_lua.h>
#include <nlohmann/json.hpp>
#include <yaml.h>
#include <fstream>
#include <charconv>
#include <climits>
#include <limits>
#include <set>
#include <system_error>

namespace shiba30::frontend {
using J=nlohmann::json;
namespace fs=std::filesystem;
namespace {
[[noreturn]] void bad(std::string message) { throw profile_error(std::move(message)); }
void keys(const J& value,std::initializer_list<std::string_view> allowed) {
    if(!value.is_object())bad("expected a manifest mapping");
    for(auto it=value.begin();it!=value.end();++it)
        if(std::find(allowed.begin(),allowed.end(),it.key())==allowed.end())bad("unknown manifest key: "+it.key());
}
std::string scalar(const J& j) {
    if(!j.is_string())bad("expected a manifest scalar");
    auto s=j.get<std::string>();
    if(s.find('\0')!=s.npos)bad("NUL in manifest scalar");
    return s;
}
std::string get(const J& j,const char*k,std::string def={}) {
    return j.contains(k)?scalar(j.at(k)):def;
}
std::string required(const J& j,const char*k) {
    auto s=get(j,k);if(s.empty())bad(std::string("missing manifest key: ")+k);return s;
}
bool boolean(const J& j) {
    auto s=scalar(j);if(s=="true")return true;if(s=="false")return false;bad("expected true or false");
}
long long integer(const J& value) {
    auto s=scalar(value);long long n{};auto [p,ec]=std::from_chars(s.data(),s.data()+s.size(),n);
    if(ec!=std::errc{}||p!=s.data()+s.size())bad("expected integer manifest scalar");
    return n;
}
J convert(yaml_document_t& doc,int index,std::set<int>& active,std::size_t depth,std::size_t& count) {
    if(depth>64||++count>100000||!active.insert(index).second)bad("YAML graph limit or cycle");
    struct erase{std::set<int>&a;int i;~erase(){a.erase(i);}} guard{active,index};
    auto* n=yaml_document_get_node(&doc,index);if(!n)bad("invalid YAML node");
    if(n->type==YAML_SCALAR_NODE)return std::string(reinterpret_cast<const char*>(n->data.scalar.value),n->data.scalar.length);
    if(n->type==YAML_SEQUENCE_NODE) {
        J a=J::array();for(auto p=n->data.sequence.items.start;p!=n->data.sequence.items.top;++p)
            a.push_back(convert(doc,*p,active,depth+1,count));return a;
    }
    if(n->type==YAML_MAPPING_NODE) {
        J o=J::object();
        for(auto p=n->data.mapping.pairs.start;p!=n->data.mapping.pairs.top;++p) {
            auto k=scalar(convert(doc,p->key,active,depth+1,count));
            if(o.contains(k))bad("duplicate YAML key: "+k);
            o[k]=convert(doc,p->value,active,depth+1,count);
        }
        return o;
    }
    bad("unsupported YAML node");
}
J yaml(std::string_view bytes) {
    yaml_parser_t parser;
    if(!yaml_parser_initialize(&parser))bad("cannot initialize YAML parser");
    struct cleanup{yaml_parser_t *p;~cleanup(){yaml_parser_delete(p);}} pguard{&parser};
    yaml_parser_set_input_string(&parser,reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size());
    yaml_document_t doc;
    if(!yaml_parser_load(&parser,&doc))bad(std::string("YAML: ")+(parser.problem?parser.problem:"parse error"));
    struct dcleanup{yaml_document_t *p;~dcleanup(){yaml_document_delete(p);}} dguard{&doc};
    if(!yaml_document_get_root_node(&doc))bad("empty manifest");
    std::set<int> active;std::size_t count=0;auto result=convert(doc,1,active,0,count);
    yaml_document_t extra;
    if(!yaml_parser_load(&parser,&extra))bad("invalid trailing YAML");
    dcleanup eguard{&extra};
    if(yaml_document_get_root_node(&extra))bad("only one YAML manifest document is allowed");
    return result;
}
fs::path local_path(const fs::path& base,const std::string& path) {
    if(path.empty())bad("empty provider path");
    fs::path p(path);if(p.is_relative())p=base/p;return p.lexically_normal();
}
std::string script_source(const J& j,const fs::path& base) {
    if(j.contains("file")==j.contains("source"))bad("select exactly one of file or source");
    auto source=j.contains("file")?read_profile_file(local_path(base,required(j,"file")),8u<<20):scalar(j.at("source"));
    if(source.find('\0')!=source.npos)bad("NUL in provider source");
    return source;
}
sh_slot atx_slot(std::string_view s) {
    if(s=="declaration")return SH_DECLARATION;if(s=="statement")return SH_STATEMENT;if(s=="primary")return SH_PRIMARY;
    bad("unknown ATX slot: "+std::string(s));
}
sh_phase lua_phase(std::string_view s) {
    if(s=="desugar")return SH_DESUGAR;if(s=="analyze")return SH_ANALYZE;if(s=="transform")return SH_TRANSFORM;if(s=="adapt")return SH_ADAPT;
    bad("unknown Lua phase: "+std::string(s));
}
void array(const J& j) {if(!j.is_array())bad("expected manifest sequence");}
void json_keys(const J& j,std::initializer_list<std::string_view> fields) {
    keys(j,fields);
}
sh_id id(const J& j,const sh_context*c) {
    if(!j.is_number_unsigned()&&!j.is_number_integer())bad("non-integer semantic node ID");
    if(j.is_number_integer()&&j.get<std::int64_t>()<0)bad("negative semantic node ID");
    auto v=j.get<std::uint64_t>();if(v>=SH_NONE||v>=sh_count(c,SH_AST))bad("invalid semantic node ID");return static_cast<sh_id>(v);
}
std::string text(const J& j) {
    if(!j.is_string())bad("semantic field must be a string");
    return scalar(j);
}
bool flag(const J& j,const char*k) {
    if(!j.contains(k))return false;
    if(!j.at(k).is_boolean())bad("semantic flag must be Boolean");
    return j.at(k).get<bool>();
}
std::uint64_t natural(const J& j,const char*k) {
    if(!j.contains(k))return 0;
    auto& x=j.at(k);if(!x.is_number_unsigned()&&!(x.is_number_integer()&&x.get<std::int64_t>()>=0))bad("semantic integer must be nonnegative");
    return x.get<std::uint64_t>();
}
struct ScriptModel {
    std::string engine,script,file,name;
    static int append(void* user,const void*p,std::size_t n) noexcept {
        try {
            auto&s=*static_cast<std::string*>(user);
            if((!p&&n)||n>(8u<<20)-s.size())return 0;
            if(n)s.append(static_cast<const char*>(p),n);
            return 1;
        }catch(...){return 0;}
    }
    static sh_semantic_state run(sh_context*c,void*u) noexcept {
        try {
            auto&s=*static_cast<ScriptModel*>(u);
            if(!sh_scripts_allowed(c))bad("script semantic model disabled by policy");
            std::size_t size{};auto*source=sh_source(c,&size);
            sh_script_data data{s.file.c_str(),source,s.name.c_str(),1,c,source,size};
            std::string result;char error[1024]{};
            auto invoke=s.engine=="lua"?sh_lua:sh_tcl;
            if(!invoke(s.script.c_str(),&data,append,&result,error,sizeof error))bad(error[0]?error:"semantic script failed");
            auto model=J::parse(result);
            json_keys(model,{"status","types","declarations","visible","diagnostics"});
            auto status=text(model.at("status"));
            sh_semantic_state state=status=="checked"?SH_SEMANTIC_CHECKED:status=="incomplete"?SH_SEMANTIC_INCOMPLETE:status=="invalid"?SH_SEMANTIC_INVALID:SH_SEMANTIC_NOT_RUN;
            if(state==SH_SEMANTIC_NOT_RUN)bad("unknown semantic model status");
            for(const auto*k:{"types","declarations","visible","diagnostics"})
                if(model.contains(k)&&(!model.at(k).is_array()||model.at(k).size()>200000))bad("invalid or oversized semantic records");
            std::set<sh_id> typed,declared;
            for(const auto& record:model.value("types",J::array())) {
                json_keys(record,{"node","spelling","pointers","is_unsigned","read_only","has_extent","extent"});
                auto node=id(record.at("node"),c);auto spelling=text(record.at("spelling"));
                auto pointers=natural(record,"pointers"),extent=natural(record,"extent");
                if(!typed.insert(node).second||spelling.empty()||pointers>std::numeric_limits<unsigned>::max()||extent>SIZE_MAX)bad("invalid or duplicate semantic type");
                sh_semantic_type type{spelling.c_str(),static_cast<unsigned>(pointers),flag(record,"is_unsigned"),flag(record,"read_only"),
                    flag(record,"has_extent"),static_cast<std::size_t>(extent)};
                if(!sh_semantic_publish_type(c,node,&type))bad(sh_error(c));
            }
            for(const auto& record:model.value("declarations",J::array())) {
                json_keys(record,{"node","declaration"});auto node=id(record.at("node"),c);
                if(!declared.insert(node).second||!sh_semantic_publish_declaration(c,node,id(record.at("declaration"),c)))bad("invalid declaration binding");
            }
            for(const auto& record:model.value("visible",J::array())) {
                json_keys(record,{"node","name"});auto name=text(record.at("name"));
                if(name.empty()||!sh_semantic_publish_visible(c,id(record.at("node"),c),name.c_str()))bad("invalid visible name");
            }
            for(const auto& record:model.value("diagnostics",J::array())) {
                json_keys(record,{"node","code","message","warning"});
                auto code=text(record.at("code")),message=text(record.at("message"));
                auto node=record.contains("node")&&!record.at("node").is_null()?id(record.at("node"),c):SH_NONE;
                if(code.empty()||message.empty()||!sh_semantic_emit(c,node,code.c_str(),message.c_str(),flag(record,"warning")))bad("invalid semantic diagnostic");
            }
            return state;
        }catch(const std::exception&e){sh_fail(c,e.what());return SH_SEMANTIC_INVALID;}
        catch(...){sh_fail(c,"script semantic provider failed");return SH_SEMANTIC_INVALID;}
    }
};
namespace ir=shiba30::frontend_ir;
std::vector<std::string> strings(const J& j) {
    array(j);std::vector<std::string> out;
    if(j.size()>1024)bad("IR string sequence limit");
    for(auto& x:j)out.push_back(text(x));
    return out;
}
ir::literal_kind literal(std::string_view k) {
    if(k=="signed64")return ir::literal_kind::signed64;
    if(k=="unsigned64")return ir::literal_kind::unsigned64;
    if(k=="boolean")return ir::literal_kind::boolean;
    if(k=="finite64")return ir::literal_kind::finite64;
    bad("unknown IR literal kind");
}
service lowering_service(const std::string& profile_name,const J& config,const fs::path& base) {
    keys(config,{"engine","file","source","dialects","ast_contract"});
    auto engine=get(config,"engine","lua");
    if(engine!="lua"&&engine!="tcl")bad("unsupported IR script engine");
    auto script=script_source(config,base);
    auto filename=config.contains("file")?local_path(base,required(config,"file")).string():"<"+profile_name+".ir>";
    auto catalog=std::make_shared<ir::dialect_registry>();
    if(config.contains("dialects")){
        array(config.at("dialects"));
        for(const auto& item:config.at("dialects")) {
            keys(item,{"namespace","operations"});
            ir::dialect_schema dialect{required(item,"namespace"),{}};
            array(item.at("operations"));
            for(const auto& op:item.at("operations")){
                keys(op,{"name","operands","results","effects","literals"});
                ir::operation_schema spec{{required(op,"name"),strings(op.at("operands")),strings(op.at("results")),
                    0,0,strings(op.at("effects"))},{}};
                if(op.contains("literals"))for(const auto& k:strings(op.at("literals")))spec.literals.push_back(literal(k));
                dialect.operations.push_back(std::move(spec));
            }
            catalog->add(dialect);
        }
    }
    ir::front::Contract contract;
    auto& kinds=config.at("ast_contract");
    if(!kinds.is_object()||kinds.empty())bad("lowering requires explicit AST contracts");
    for(auto it=kinds.begin();it!=kinds.end();++it) {
        keys(it.value(),{"min","max","named"});
        auto min=integer(it.value().at("min")),max=integer(it.value().at("max"));
        if(min<0||max<min||max>1000000)bad("invalid IR AST arity contract");
        contract.emplace(it.key(),ir::front::Rule{static_cast<ir::front::Id>(min),static_cast<ir::front::Id>(max),
            it.value().contains("named")?boolean(it.value().at("named")):false});
    }
    service s;s.name=profile_name+".lowering";s.kind=role::lowering;
    s.install_scoped=[catalog,contract,engine,script,filename,profile_name](sh_context*c,lifetime&l) {
        auto* adapter=l.make<ir::graph_adapter>([=](const sh_context* original) {
            if(!sh_scripts_allowed(original))bad("script lowering disabled by policy");
            auto snapshot=ir::export_ast(original,contract,profile_name+".prepared");
            auto& prepared=snapshot.source().prepared();
            sh_script_data data{filename.c_str(),prepared.c_str(),profile_name.c_str(),1,original,prepared.data(),prepared.size()};
            std::string result;char error[1024]{};
            auto invoke=engine=="lua"?sh_lua:sh_tcl;
            if(!invoke(script.c_str(),&data,ScriptModel::append,&result,error,sizeof error))
                bad(error[0]?error:"IR script failed");
            auto parsed=J::parse(result);
            json_keys(parsed,{"operations"});
            auto& list=parsed.at("operations");array(list);if(list.size()>4096)bad("IR operation limit");
            std::vector<ir::operation> operations;
            for(const auto& op:list) {
                json_keys(op,{"name","results","operands","literals","node","synthetic"});
                if(op.contains("node")==op.contains("synthetic"))bad("IR operation requires exactly one origin");
                ir::origin origin=op.contains("node")?ir::origin::from(id(op.at("node"),original)):
                    ir::origin::synthetic(text(op.at("synthetic")));
                operations.push_back({text(op.at("name")),strings(op.at("results")),strings(op.at("operands")),
                    op.contains("literals")?strings(op.at("literals")):std::vector<std::string>{},std::move(origin)});
            }
            return ir::export_mlvm(*catalog,operations,snapshot.source());
        });
        return adapter->install(c);
    };
    return s;
}
}
std::string read_profile_file(const fs::path& path,std::size_t limit) {
    std::ifstream in(path,std::ios::binary);
    if(!in)bad("cannot open "+path.string());
    std::string out;char buffer[65536];
    while(in.read(buffer,sizeof buffer)||in.gcount()) {
        auto n=static_cast<std::size_t>(in.gcount());if(n>limit-out.size())bad("profile file exceeds limit: "+path.string());
        out.append(buffer,n);
    }
    if(in.bad())bad("cannot read "+path.string());
    return out;
}
service script_semantic(std::string name,std::string engine,std::string script,std::string file) {
    if(engine!="lua"&&engine!="tcl")bad("unsupported semantic script engine");
    if(script.size()>(8u<<20)||script.find('\0')!=script.npos)bad("invalid semantic script");
    auto model=std::make_shared<ScriptModel>(ScriptModel{std::move(engine),std::move(script),std::move(file),name});
    service s;
    s.name=std::move(name);s.kind=role::semantic;
    s.install_scoped=[model](sh_context*c,lifetime&l){
        auto*p=l.hold(std::make_shared<ScriptModel>(*model));
        return sh_semantic_register(c,p->name.c_str(),ScriptModel::run,p)&&sh_semantic_select(c,p->name.c_str());
    };
    return s;
}
registry standard_registry() {
    auto r=core_registry();
    r.add_service({"pascal.frontend",role::parser,{},[](sh_context*c){return install_pascal(c)?1:0;}});
    r.add_service({"scheme.frontend",role::parser,{},[](sh_context*c){return install_scheme(c)?1:0;}});
    for(auto name:{"pascal","scheme"}) {
        profile p;p.name=name;p.base="ShibaCore";p.preprocess=preprocessing::none;
        p.services[role::parser]=p.name+".frontend";p.semantic_default=true;r.add_profile(std::move(p));
    }
    return r;
}
std::string load_manifest(registry& r,const fs::path& file) try {
    auto j=yaml(read_profile_file(file,1u<<20));
    keys(j,{"language","extends","abstract","preprocessing","semantic","services","syntax","extensions","frontend_ir"});
    profile p;p.name=required(j,"language");p.base=get(j,"extends","ShibaCore");
    if(j.contains("abstract"))p.abstract=boolean(j.at("abstract"));
    if(j.contains("preprocessing")) {
        auto prep=scalar(j.at("preprocessing"));
        if(prep=="none")p.preprocess=preprocessing::none;
        else if(prep=="c23")p.preprocess=preprocessing::c23;
        else if(prep=="custom")p.preprocess=preprocessing::custom;
        else bad("unknown preprocessing policy");
    }
    auto base=fs::absolute(file).parent_path();
    registry trial=r;
    auto bind=[&](service s){
        auto kind=s.kind;auto name=s.name;
        if(p.services.contains(kind))bad("duplicate primary service role: "+std::string(role_name(kind)));
        trial.add_service(std::move(s));p.services[kind]=std::move(name);
    };
    auto extend=[&](service s){p.extensions.push_back(s.name);trial.add_service(std::move(s));};
    if(j.contains("services")) {
        auto& m=j.at("services");if(!m.is_object())bad("services must be a mapping");
        for(auto it=m.begin();it!=m.end();++it)p.services[parse_role(it.key())]=scalar(it.value());
    }
    if(j.contains("syntax")) {
        auto& syntax=j.at("syntax");
        keys(syntax,{"lexer","parser","grammar","start","executable","plugin","ast","root_type"});
        if(syntax.contains("lexer")){
            auto rules=syntax.at("lexer");
            if(rules.is_string())rules=yaml(read_profile_file(local_path(base,scalar(rules)),1u<<20));
            array(rules);std::vector<lexer_rule> schema;
            for(const auto& item:rules){
                keys(item,{"kind","pattern","skip","literal"});
                schema.push_back({required(item,"kind"),required(item,"pattern"),
                    item.contains("skip")?boolean(item.at("skip")):false,
                    item.contains("literal")?boolean(item.at("literal")):false});
            }
            auto dfa=std::make_shared<dfa_lexer>(schema);
            service s;s.name=p.name+".lexer";s.kind=role::lexer;
            s.install_scoped=[dfa](sh_context*c,lifetime&l){return l.hold(std::make_shared<dfa_lexer>(*dfa))->install(c)?1:0;};
            bind(std::move(s));
        }
        if(syntax.contains("parser")) {
            auto name=p.name+".parser";auto engine=required(syntax,"parser");provider_install install;
            if(engine=="tokens")install=[name](sh_context*c){
                return sh_register(c,SH_LANGUAGE,name.c_str(),token_tree_parser,nullptr)&&sh_set_language(c,name.c_str());};
            else if(engine=="tria")install=tria_parser(name,read_profile_file(local_path(base,required(syntax,"grammar")),8u<<20),get(syntax,"start"));
            else if(engine=="aurocks")install=aurocks_parser(name,local_path(base,required(syntax,"executable")).string());
            else if(engine=="neotmg")install=neotmg_parser(name,local_path(base,required(syntax,"executable")).string(),
                local_path(base,required(syntax,"grammar")).string(),
                syntax.contains("plugin")?local_path(base,required(syntax,"plugin")).string():std::string{});
            else bad("unknown parser provider "+engine);
            bind({name,role::parser,{},std::move(install)});
        }
        if(syntax.contains("ast")) {
            auto name=p.name+".ast";
            bind({name,role::ast,{},asdl_contract(read_profile_file(local_path(base,required(syntax,"ast")),8u<<20),required(syntax,"root_type"))});
        }
    }
    if(j.contains("semantic")) {
        auto& sem=j.at("semantic");
        if(sem.is_string())p.semantic_default=boolean(sem);
        else {
            keys(sem,{"engine","file","source","enabled"});
            auto name=p.name+".semantic";
            bind(script_semantic(name,get(sem,"engine","lua"),script_source(sem,base),
                sem.contains("file")?local_path(base,required(sem,"file")).string():"<"+name+">"));
            p.semantic_default=sem.contains("enabled")?boolean(sem.at("enabled")):true;
        }
    }
    if(j.contains("frontend_ir"))bind(lowering_service(p.name,j.at("frontend_ir"),base));
    if(j.contains("extensions")) {
        const auto& ext=j.at("extensions");
        keys(ext,{"atx","lua_stages","token_macros","services","remove"});
        if(ext.contains("services")) {array(ext.at("services"));for(auto&s:ext.at("services"))p.extensions.push_back(scalar(s));}
        if(ext.contains("remove")) {array(ext.at("remove"));for(auto&s:ext.at("remove"))p.remove_extensions.push_back(scalar(s));}
        if(ext.contains("atx")) {
            array(ext.at("atx"));std::size_t n=0;
            for(auto& a:ext.at("atx")) {
                keys(a,{"slot","label","keyword","file","source","priority","max_tokens"});
                auto slot=atx_slot(required(a,"slot"));auto label=required(a,"label"),keyword=get(a,"keyword"),grammar=script_source(a,base);
                auto priority=a.contains("priority")?integer(a.at("priority")):0;
                auto max=a.contains("max_tokens")?integer(a.at("max_tokens")):0;
                if(priority<INT_MIN||priority>INT_MAX||max<0||max>512)bad("ATX priority or token count out of range");
                extend({p.name+".atx."+std::to_string(++n),role::extension,{},[=](sh_context*c){
                    sh_atx_spec spec{slot,label.c_str(),grammar.c_str(),keyword.empty()?nullptr:keyword.c_str(),static_cast<int>(priority),static_cast<std::size_t>(max)};
                    return sh_atx_register(c,&spec);
                }});
            }
        }
        if(ext.contains("lua_stages")) {
            array(ext.at("lua_stages"));std::size_t n=0;
            for(auto& stage:ext.at("lua_stages")) {
                keys(stage,{"phase","file","source"});
                auto phase=lua_phase(required(stage,"phase"));auto script=script_source(stage,base);
                extend({p.name+".lua."+std::to_string(++n),role::extension,{},[phase,script](sh_context*c){return sh_lua_stage(c,phase,script.c_str());}});
            }
        }
        if(ext.contains("token_macros")) {
            array(ext.at("token_macros"));
            auto macros=std::make_shared<token_macros>();
            for(auto& m:ext.at("token_macros")) {
                keys(m,{"name","template"});
                auto name=required(m,"name"),templ=required(m,"template");
                macros->add(name,[templ](const token_invocation& inv,token_macro_context& ctx){
                    std::string result;std::optional<std::string> fresh;
                    for(std::size_t at=0;at<templ.size();) {
                        if(std::string_view(templ).substr(at).starts_with("{{body}}")){result+=inv.body;at+=8;}
                        else if(std::string_view(templ).substr(at).starts_with("{{gensym}}")){
                            if(!fresh)fresh=ctx.gensym();result+=*fresh;at+=10;
                        }else result+=templ[at++];
                        if(result.size()>(8u<<20))bad("macro template exceeds limit");
                    }
                    return result;
                });
            }
            auto chosen=p.preprocess.value_or(trial.resolve(p.base).preprocess);
            service s;s.name=p.name+".macros";
            if(chosen==preprocessing::c23) {
                s.kind=role::token_macro;
                s.prepare=[macros](std::string_view code,std::string_view){return macros->prepare(code).text;};
            }else {
                s.kind=role::preprocessor;p.preprocess=preprocessing::custom;
                s.install_scoped=[macros](sh_context*c,lifetime& l){auto*m=l.hold(std::make_shared<token_macros>(*macros));return m->install(c)?1:0;};
            }
            bind(std::move(s));
        }
    }
    auto name=p.name;trial.add_profile(std::move(p));(void)trial.resolve(name);r=std::move(trial);return name;
} catch(const J::exception& e) {
    bad(std::string("invalid manifest: ")+e.what());
}
}
