#include <quoinstone/document.hpp>
#include <quoinstone/math.hpp>
#include "format_io.hpp"
#include "script_job.hpp"
#include "token_machine.hpp"
#include <libmeta/ParametricMacros.hpp>
#include <libmeta/Unquote.hpp>
#include <libmeta/StageBased.hpp>
#include <libfront/ASTVerifier.hpp>
#include <libfront/ASTSerializer.hpp>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <set>
#include <sstream>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <cerrno>
#include <cstring>

namespace quoinstone::document {
namespace m=firestone::meta;
namespace f=firestone::front;
namespace {
Syntax form(std::string n,m::SyntaxList c={}) {return Syntax::form(std::move(n),std::move(c));}
std::string text(const Syntax& n){if(n.kind==m::SyntaxKind::atom||n.kind==m::SyntaxKind::identifier)return n.text;std::string s;for(auto&c:n.children)s+=text(c);return s;}
std::string trim(std::string s){auto a=s.find_first_not_of(" \r\n\t");if(a==s.npos)return {};return s.substr(a,s.find_last_not_of(" \r\n\t")-a+1);}
bool safe_name(const std::string& s){return !s.empty()&&s.size()<=128&&std::all_of(s.begin(),s.end(),[](unsigned char c){return std::isalnum(c)||c=='-'||c=='_'||c==':'||c=='.';});}
struct Reader {
    const Tokens& ts; const std::map<std::string,size_t>& arities, ext;
    const std::map<std::string,std::string>& envs;bool declarations;
    size_t i=0,depth=0;
    bool is(const Token& t,std::string_view s){return t.cat==Cat::control&&t.text==s;}
    const Token& take(){if(i==ts.size())throw SourceError(ts.empty()?0:ts.back().offset,"unexpected end of document");return ts[i++];}
    void spaces(){while(i<ts.size()&&ts[i].cat==Cat::space)++i;}
    Syntax arg(){spaces();const auto&t=take();if(t.cat==Cat::begin){auto v=seq(true,{});return form("group",std::move(v));}if(t.cat==Cat::end)throw SourceError(t.offset,"unexpected group end");--i;return item();}
    std::string optional(){spaces();if(i==ts.size()||ts[i].text!="["||ts[i].cat!=Cat::other)return {};++i;std::string s;while(i<ts.size()&&ts[i].text!="]"){if(ts[i].cat==Cat::control)throw SourceError(ts[i].offset,"control sequence in option");s+=ts[i++].text;}if(i==ts.size())throw SourceError(ts.back().offset,"unclosed option");++i;return s;}
    m::SyntaxList seq(bool group,std::string env,std::string_view math={}){
        if(++depth>128)throw SourceError(i<ts.size()?ts[i].offset:0,"document nesting limit");
        m::SyntaxList out;
        while(i<ts.size()){
            auto&t=ts[i];
            if(t.cat==Cat::end){if(!group)throw SourceError(t.offset,"unmatched closing group");++i;--depth;return out;}
            if(!math.empty()&&((math=="$"&&t.cat==Cat::math)||(math!="$"&&is(t,math)))){++i;--depth;return out;}
            if(is(t,"end")){if(env.empty())throw SourceError(t.offset,"unexpected end environment");++i;auto n=trim(text(arg()));if(n!=env)throw SourceError(t.offset,"expected end{"+env+"}, got "+n);--depth;return out;}
            if(!math.empty()&&(t.cat==Cat::math||is(t,")")||is(t,"]")))throw SourceError(t.offset,"mismatched math delimiter");
            auto n=item();
            if(n.kind==m::SyntaxKind::atom&&!out.empty()&&out.back().kind==m::SyntaxKind::atom&&math.empty())out.back().text+=n.text;else out.push_back(std::move(n));
        }
        --depth;if(group||!env.empty()||!math.empty())throw SourceError(ts.empty()?0:ts.back().offset,"unterminated group, environment or math");return out;
    }
    std::string nonspace_delimiter(){
        spaces();auto t=take();
        static const std::map<std::string,std::string> named={{"{","{"},{"}","}"},{"langle","⟨"},{"rangle","⟩"},{"lbrace","{"},{"rbrace","}"},{"vert","|"},{"Vert","‖"},{"|","‖"}};
        if(t.cat==Cat::control){auto p=named.find(t.text);if(p!=named.end())return p->second;}
        else if(t.text=="("||t.text==")"||t.text=="["||t.text=="]"||t.text=="|"||t.text=="."||t.text=="<"||t.text==">")return t.text;
        throw SourceError(t.offset,"unsupported math delimiter");
    }
    Syntax item(){
        if(++depth>128)throw SourceError(i<ts.size()?ts[i].offset:0,"document nesting limit");
        struct Guard{size_t& depth;~Guard(){--depth;}} guard{depth};
        auto t=take();
        if(t.cat==Cat::begin)return form("group",seq(true,{}));
        if(t.cat==Cat::space)return Syntax::atom(" ");
        if(t.cat==Cat::math){bool display=i<ts.size()&&ts[i].cat==Cat::math;if(display)++i;auto v=seq(false,{},"$");if(display){if(i==ts.size()||ts[i].cat!=Cat::math)throw SourceError(t.offset,"unclosed display math");++i;}return form(display?"displaymath":"math",std::move(v));}
        if(t.cat==Cat::superscript||t.cat==Cat::subscript)return form(t.cat==Cat::superscript?"sup":"sub",{arg()});
        if(t.cat==Cat::active&&t.text=="~")return Syntax::atom("\xC2\xA0");
        if(t.cat!=Cat::control&&t.cat!=Cat::active){if(t.cat==Cat::parameter)throw SourceError(t.offset,"parameter marker outside macro");return Syntax::atom(t.text);}
        auto n=t.text;
        if(n=="("||n=="[")return form(n=="("?"math":"displaymath",seq(false,{},n=="("?")":"]"));
        if(n=="begin"){auto env=trim(text(arg()));auto e=envs.find(env);if(e==envs.end())throw SourceError(t.offset,"unsupported environment "+env);return form(e->second,seq(false,env));}

        if(n=="par")return form("parbreak");
        if(n=="newpage")return form("pagebreak");
        if(n=="\\")return form("break");
        if(n==" "||n=="%"||n=="#"||n=="&"||n=="_"||n=="{"||n=="}"||n=="$")return Syntax::atom(n);
        if(n=="sqrt"){auto index=optional();auto body=arg();if(index.empty())return form("sqrt",{std::move(body)});return form("root",{std::move(body),Syntax::atom(index)});}
        if(n=="left"||n=="right"){
            auto d=nonspace_delimiter();
            return form(n=="left"?"left-fence":"right-fence",{Syntax::atom(d)});
        }
        if(n=="quad")return Syntax::atom("  ");
        if(n=="qquad")return Syntax::atom("    ");
        if(n=="ldots"||n=="dots")return Syntax::atom("…");
        if(declarations&&(n=="documentclass"||n=="usepackage")){auto o=optional();auto value=arg();return form(n,{std::move(value),Syntax::atom(o)});}

        static const std::map<std::string,std::string> symbols={{"alpha","α"},{"beta","β"},{"gamma","γ"},{"delta","δ"},{"theta","θ"},{"lambda","λ"},{"pi","π"},{"sigma","σ"},{"omega","ω"},{"infty","∞"},{"times","×"},{"cdot","·"},{"le","≤"},{"ge","≥"},{"neq","≠"},{"pm","±"},{"rightarrow","→"},{"sum","∑"},{"int","∫"}};
        if(auto p=symbols.find(n);p!=symbols.end())return Syntax::atom(p->second);
        bool extension=false;size_t arity=0;
        if(auto p=arities.find(n);p!=arities.end())arity=p->second;
        else if(auto p=ext.find(n);p!=ext.end()){arity=p->second;extension=true;}
        else throw SourceError(t.offset,"undefined or unsupported command \\"+n);
        m::SyntaxList args;for(size_t j=0;j<arity;++j)args.push_back(arg());
        return extension?m::make_ast_extension(n,std::move(args)):form(n,std::move(args));
    }
};
DocumentNode lower(const Syntax& s,const std::string& file){
    if(s.kind==m::SyntaxKind::atom)return {"text",s.text,{}, {file,0,0}};
    if(s.kind!=m::SyntaxKind::form)throw std::runtime_error("unexpanded syntax object: "+s.text);
    std::vector<DocumentNode> c;for(auto&x:s.children)c.push_back(lower(x,file));
    return {s.text,{},std::move(c),{file,0,0}};
}
std::string content(const DocumentNode& n){if(n.kind=="text"||(n.kind=="ref"&&n.children.empty()))return n.text;std::string s;for(auto& c:n.children)s+=content(c);return s;}
void flatten_groups(std::vector<DocumentNode>& dst,DocumentNode n){
    if(n.kind=="group"){for(auto& c:n.children)flatten_groups(dst,std::move(c));}
    else dst.push_back(std::move(n));
}
bool block(std::string_view k){return k=="h1"||k=="h2"||k=="h3"||k=="ul"||k=="ol"||k=="blockquote"||k=="center"||k=="displaymath"||k=="pagebreak"||k=="titleblock"||k=="toc";}
void paragraphs(DocumentNode& n){
    if(n.kind=="ul"||n.kind=="ol"){
        std::vector<DocumentNode> raw;for(auto& c:n.children)flatten_groups(raw,std::move(c));n.children.clear();DocumentNode* item=nullptr;
        for(auto& c:raw){if(c.kind=="item-marker"){n.children.emplace_back("li");item=&n.children.back();}else if(item)item->children.push_back(std::move(c));else if(!trim(content(c)).empty())throw std::runtime_error("list content before first item");}
        for(auto& c:n.children)paragraphs(c);
        return;
    }
    if(n.kind!="document"&&n.kind!="blockquote"&&n.kind!="center"&&n.kind!="li"){for(auto& c:n.children)paragraphs(c);
        return;}
    std::vector<DocumentNode> raw;for(auto& c:n.children)flatten_groups(raw,std::move(c));n.children.clear();DocumentNode p("p");
    auto flush=[&]{if(!trim(content(p)).empty()||std::any_of(p.children.begin(),p.children.end(),[](auto&x){return x.kind=="label"||x.kind=="ref";}))n.children.push_back(std::move(p));p=DocumentNode("p");};
    for(auto& c:raw){if(c.kind=="parbreak"){flush();}else if(block(c.kind)){flush();paragraphs(c);n.children.push_back(std::move(c));}else{if(c.kind=="text"&&p.children.empty()){auto first=c.text.find_first_not_of(" \r\n\t");c.text=first==c.text.npos?std::string{}:c.text.substr(first);}p.children.push_back(std::move(c));}}flush();
}
void metadata(Document& d,DocumentNode& n,std::string& options,std::vector<std::string>& requested){
    std::vector<DocumentNode> next;
    for(auto& c:n.children){
        if(c.kind=="title"||c.kind=="author"||c.kind=="date"||c.kind=="language"){
            auto v=trim(content(c));if(c.kind=="title")d.title=v;else if(c.kind=="author")d.author=v;else if(c.kind=="language")d.language=v;
        }else if(c.kind=="documentclass"){
            d.class_name=trim(content(c.children.at(0)));options=content(c.children.at(1));
        }else if(c.kind=="usepackage"){
            std::stringstream s(content(c.children.at(0)));std::string p;while(std::getline(s,p,','))requested.push_back(trim(p));
        }else if(c.kind=="group"){metadata(d,c,options,requested);next.push_back(std::move(c));}
        else next.push_back(std::move(c));
    }n.children=std::move(next);
}
void resolve(Document& d){
    std::map<std::string,std::string> labels;
    std::vector<std::pair<std::string,std::string>> headings;
    unsigned a=0,b=0,c=0;std::string current;
    auto visit=[&](auto&& self,DocumentNode& n)->void{
        if(n.kind=="h1"){++a;b=c=0;current=std::to_string(a);}
        else if(n.kind=="h2"){++b;c=0;current=std::to_string(a)+"."+std::to_string(b);}
        else if(n.kind=="h3"){++c;current=std::to_string(a)+"."+std::to_string(b)+"."+std::to_string(c);}
        if(n.kind=="h1"||n.kind=="h2"||n.kind=="h3"){n.tags["number"]=current;n.tags["id"]="heading-"+current;headings.emplace_back(current,content(n));}
        if(n.kind=="label"){auto k=trim(content(n));if(!safe_name(k)||current.empty()||!labels.emplace(k,current).second)throw std::runtime_error("invalid/duplicate label "+k);n.text=k;n.children.clear();}
        for(auto& c:n.children)self(self,c);
    };visit(visit,d.root);
    auto refs=[&](auto&& self,DocumentNode& n)->void {
        if(n.kind=="ref"){auto k=trim(content(n));auto l=labels.find(k);if(l==labels.end())throw std::runtime_error("unresolved reference: "+k);n.tags["target"]=k;n.text=l->second;n.children.clear();}
        else if(n.kind=="toc"){for(auto& h:headings)n.children.emplace_back("tocentry",h.second,std::vector<DocumentNode>{},f::Span{},f::Tags{{"number",h.first}});}
        else if(n.kind=="maketitle"){n.kind="titleblock";n.children={{"h1",{},{{"text",d.title}}}};if(!d.author.empty())n.children.emplace_back("p","",std::vector<DocumentNode>{{"text",d.author}});}
        else for(auto& c:n.children)self(self,c);
    };refs(refs,d.root);
}
f::Contract document_contract(){
    f::Contract c;for(auto k:{"document","group","p","strong","em","mono","underline","h1","h2","h3","ul","ol","li","blockquote","center","math","displaymath","sup","sub","sqrt","titleblock","toc","href","url","footnote","cite"})c[k]={};
    for(auto k:{"text","label","ref","tocentry","break","pagebreak","parbreak","item-marker"})c[k]={0,0};
    c["frac"]={2,2};c["root"]={2,2};c["left-fence"]={1,1};c["right-fence"]={1,1};c["mathtext"]={1,1};c["over"]={0,0};c["atop"]={0,0};c["href"]={2,2};
    for(auto k:{"url","sqrt","sup","sub","strong","em","mono","underline"})c[k]={1,1};
    return c;
}
std::string scripts(std::string source,const std::map<std::string,Compiler::Script>& registered){
    // Explicit script commands are recognized before TeX tokenization. No
    // evaluator is installed by default. Comments and escaped braces are skipped.
    std::string out;size_t pos=0;
    while(pos<source.size()){
        size_t start=pos;
        if(source[pos]=='%'){auto end=source.find('\n',pos);if(end==source.npos)end=source.size();out+=source.substr(pos,end-pos);pos=end;continue;}
        if(source[pos]!='\\'){out+=source[pos++];continue;}
        ++pos;
        if(pos==source.size()){out+='\\';break;}
        if(!std::isalpha(static_cast<unsigned char>(source[pos]))){out+=source.substr(start,2);++pos;continue;}
        while(pos<source.size()&&std::isalpha(static_cast<unsigned char>(source[pos])))++pos;
        auto name=source.substr(start+1,pos-start-1);
        auto cb=registered.find(name);
        if(cb==registered.end()){out+=source.substr(start,pos-start);continue;}
        while(pos<source.size()&&std::isspace(static_cast<unsigned char>(source[pos])))++pos;
        if(pos==source.size()||source[pos++]!='{')throw SourceError(start,"script requires braced source");
        size_t begin=pos,depth=1;char quote=0;while(pos<source.size()&&depth){char ch=source[pos++];if(quote){if(ch=='\\'&&pos<source.size())++pos;else if(ch==quote)quote=0;}else if(ch=='\''||ch=='"')quote=ch;else if(ch=='{')++depth;else if(ch=='}')--depth;}
        if(depth)throw SourceError(start,"unterminated script");
        out+=cb->second(std::string_view(source).substr(begin,pos-begin-1));if(out.size()>8*1024*1024)throw SourceError(start,"script output limit");
    }return out;
}
std::string load_format(std::string name) {
    namespace fs = std::filesystem;
    fs::path file(std::move(name));
    if (!file.has_extension()) file += ".fmt";
    std::vector<fs::path> paths{fs::current_path()};
    if (!file.has_parent_path()) {
        if (const auto* search = std::getenv("TEXFORMATS")) {
            std::istringstream list(search);
            for (std::string dir; std::getline(list, dir, ':');)
                if (!dir.empty()) paths.emplace_back(dir);
        }
    }
    for (const auto& dir : paths) {
        auto path = dir / file;
        if (!fs::is_regular_file(path)) continue;
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (size < 0 || size > static_cast<std::streamoff>(format_io::limit))
            throw std::runtime_error("invalid format size: " + path.string());
        std::string bytes(static_cast<std::size_t>(size), '\0');
        input.seekg(0);
        if (!input.read(bytes.data(), size)) throw std::runtime_error("cannot read format: " + path.string());
        return bytes;
    }
    throw std::runtime_error("cannot find Quoinstone format " + file.string());
}
}
Compiler::Compiler():contract_(document_contract()){
    register_class("plain",m::MetaClass(Syntax::identifier("plain"),{{Syntax::identifier("fontsize"),Syntax::atom("11")},{Syntax::identifier("papersize"),Syntax::atom("letter")}}));
    for(auto [name,node]:std::map<std::string,std::string>{{"frac","frac"},{"sqrt","sqrt"},{"text","mathtext"},{"over","over"},{"atop","atop"}}){
        arities_[name]=name=="frac"?2:(name=="over"||name=="atop")?0:1;
        if(name!=node)define_node(name,node,arities_[name]);
    }
}
void Compiler::define_node(std::string n,std::string node,size_t arity){
    if(n==node){if(!safe_name(n)||arity>32)throw std::invalid_argument("invalid semantic command");arities_[n]=arity;return;}
    define(std::move(n),arity,[node=std::move(node)](const Syntax& s,m::ExpansionContext&)->std::optional<Syntax>{return form(node,s.children);});
}
void Compiler::register_environment(std::string name,std::string node){if(!safe_name(name)||!safe_name(node))throw std::invalid_argument("invalid environment");environments_[std::move(name)]=std::move(node);}
void Compiler::set_default_class(std::string name){if(!classes_.count(name))throw std::invalid_argument("unknown default class");default_class_=std::move(name);}
void Compiler::define(std::string n,size_t arity,m::Macro macro){if(!safe_name(n)||arity>32)throw std::invalid_argument("invalid structural macro");macros_.define(n,std::move(macro));arities_[n]=arity;}
void Compiler::define_extension(std::string n,size_t arity,m::Macro macro){if(!safe_name(n)||arity>32)throw std::invalid_argument("invalid AST extension");extensions_.define(n,std::move(macro));extension_arities_[n]=arity;}
void Compiler::add_transform(Transform t){if(!t)throw std::invalid_argument("empty source transform");transforms_.push_back(std::move(t));}
void Compiler::register_script(std::string name,Script s){if(!safe_name(name)||!s)throw std::invalid_argument("invalid script");scripts_[std::move(name)]=std::move(s);}
void Compiler::register_document_script(std::string name,DocumentScript script) {
    if(!safe_name(name)||!script)throw std::invalid_argument("invalid document script");
    document_scripts_[std::move(name)]=std::move(script);
}
void Compiler::register_package(std::string name,Package p){if(!safe_name(name)||!p)throw std::invalid_argument("invalid package");packages_[std::move(name)]=std::move(p);}
void Compiler::register_class(std::string name,m::MetaClass schema){if(!safe_name(name))throw std::invalid_argument("invalid document class");classes_.insert_or_assign(std::move(name),std::move(schema));}
std::string Compiler::prepare_source(std::string_view source) const {
    if(source.size()>8*1024*1024)throw SourceError(0,"source limit exceeded");
    std::string prepared(source);
    for (const auto& transform : transforms_) {
        prepared=transform(prepared);
        if(prepared.size()>8*1024*1024)throw SourceError(0,"source transform limit exceeded");
    }
    return scripts(std::move(prepared),scripts_);
}
Document Compiler::parse(std::string_view source,std::string file){
    return parse_document(source,std::move(file),{});
}
Document Compiler::parse_document(std::string_view source,std::string file,const Options& options,std::string* dump){
    // Per-document copy prevents package definitions from leaking into later documents.
    Compiler session=*this;
    ScriptJob scripts(session.document_scripts_,file,session.format_declarations_,options.texlib);
    auto format = options.tex_format;
    if (!dump && format.empty())
        if (const auto* configured = std::getenv("QUOINTEX_FORMAT")) format = configured;
    if (dump && !format.empty()) throw std::invalid_argument("a format dump starts with fresh state");
    // Restore action indices before queuing any commands from the new document.
    auto format_bytes = format.empty() ? std::string{} : load_format(format);
    std::optional<format_io::Reader> snapshot;
    if (!format.empty()) {
        snapshot.emplace(format_bytes);
        scripts.load(*snapshot);
    }
    TokenMachine machine(scripts.prepare(session.prepare_source(source),options.format_script));
    if (snapshot) {
        machine.load(*snapshot);
        if (!snapshot->done()) format_io::invalid();
    }
    TokenMachine::Script run_script;
    {
        ScriptBindings bindings;
        bindings.get_count=[&](unsigned index){return std::to_string(machine.get_count(index));};
        bindings.set_count=[&](unsigned index,int value){machine.set_count(index,value);};
        bindings.expand=[&](std::string_view text){return machine.expand_script_tokens(text);};
        bindings.define_macro=[&](const std::string& name,unsigned arity,std::string_view text){
            machine.define_script_macro(name,arity,text);
        };
        bindings.register_package=[&](const std::string& name){
            session.packages_.try_emplace(name,[](Compiler&){});
        };
        if (session.format_declarations_)
            bindings.register_class=[&](const std::string& name,const std::string& size,const std::string& paper){
                session.register_class(name,m::MetaClass(Syntax::identifier(name),{
                    {Syntax::identifier("fontsize"),Syntax::atom(size)},
                    {Syntax::identifier("papersize"),Syntax::atom(paper)}}));
            };
        run_script=[&,bindings=std::move(bindings)](std::size_t id,TokenMachine&){return scripts.execute(id,bindings);};
    }
    auto tokens=machine.run(run_script, [&](std::string_view name, std::string_view parent) {
        return scripts.input(name, parent);
    }, plain_tex_, dump != nullptr);
    if (dump) {
        format_io::Writer writer;
        writer.raw(format_io::magic);
        scripts.dump(writer);
        machine.dump(writer);
        *dump = std::move(writer.bytes);
        return {};
    }
    // Locate explicit package declarations before parsing structural commands.
    std::set<std::string> loaded;
    for(size_t i=0;i<tokens.size();++i)if(session.format_declarations_&&tokens[i].cat==Cat::control&&tokens[i].text=="usepackage"){
        size_t j=i+1;while(j<tokens.size()&&tokens[j].cat==Cat::space)++j;
        if(j<tokens.size()&&tokens[j].text=="[")throw SourceError(tokens[j].offset,"package options are not supported");
        while(j<tokens.size()&&tokens[j].cat==Cat::space)++j;
        if(j==tokens.size()||tokens[j++].cat!=Cat::begin)throw SourceError(tokens[i].offset,"usepackage needs a group");
        std::string names;while(j<tokens.size()&&tokens[j].cat!=Cat::end)names+=tokens[j++].text;
        if(j==tokens.size())throw SourceError(tokens[i].offset,"unterminated package");
        std::stringstream ss(names);std::string name;while(std::getline(ss,name,',')){name=trim(name);auto it=session.packages_.find(name);if(it==session.packages_.end())throw SourceError(tokens[i].offset,"unknown package "+name);if(loaded.insert(name).second){auto load=it->second;load(session);}}
    }
    Reader reader{tokens,session.arities_,session.extension_arities_,session.environments_,session.format_declarations_};
    auto tree=form("document",reader.seq(false,{}));
    m::ExpansionLimits lim{50000,256,500000};
    tree=m::expand_stages(session.macros_,tree,{0},lim);
    tree=session.extensions_.expand(tree,0,lim);
    tree=session.macros_.expand(tree,0,lim);
    tree=session.ppx_.run(std::move(tree),1);
    auto rewritten=session.rewriter_.run(std::move(tree));if(rewritten.stop!=firestone::rewrite::RewriteStop::NormalForm)throw std::runtime_error("document rewrite budget exceeded");
    Document d;d.class_name=session.default_class_;d.root=lower(rewritten.syntax,file);
    if(d.root.kind!="document")throw std::runtime_error("document root required");
    std::string class_options;std::vector<std::string> requested;metadata(d,d.root,class_options,requested);
    auto clazz=session.classes_.find(d.class_name);if(clazz==session.classes_.end())throw std::runtime_error("unknown document class: "+d.class_name);
    m::Protocol publishable(Syntax::identifier("layout"),{Syntax::identifier("fontsize"),Syntax::identifier("papersize")});
    if(!publishable.matches(clazz->second))throw std::runtime_error("document class does not satisfy layout protocol");
    std::vector<m::MetaBinding> values;std::stringstream os(class_options);std::string setting;while(std::getline(os,setting,',')){setting=trim(setting);if(setting=="10pt"||setting=="11pt"||setting=="12pt")values.emplace_back(Syntax::identifier("fontsize"),Syntax::atom(setting.substr(0,2)));else if(setting=="a4paper"||setting=="letterpaper")values.emplace_back(Syntax::identifier("papersize"),Syntax::atom(setting=="a4paper"?"a4":"letter"));else if(!setting.empty())throw std::runtime_error("unsupported document class option: "+setting);}
    m::MetaObject obj(clazz->second,std::move(values));auto fs=obj.find(Syntax::identifier("fontsize"));auto ps=obj.find(Syntax::identifier("papersize"));
    const auto& font_size=scripts.font_size().empty()?fs->text:scripts.font_size();
    std::size_t parsed=0;
    d.font_size=std::stod(font_size,&parsed);
    if(parsed!=font_size.size()||!(d.font_size>=6&&d.font_size<=72))throw std::runtime_error("invalid class font size");
    const auto& paper_size=scripts.paper_size().empty()?ps->text:scripts.paper_size();
    if(paper_size!="a4"&&paper_size!="letter")throw std::runtime_error("invalid class paper size");
    d.a4=paper_size=="a4";
    if(!safe_name(d.language))throw std::runtime_error("invalid document language");
    auto root=d.dependencies.add_node(file.empty()?"<memory>":file);for(auto& p:loaded){auto id=d.dependencies.add_node("package:"+p);d.dependencies.add_edge(root,id);}
    resolve(d);paragraphs(d.root);
    auto errors=f::verify_ast(d.root,session.contract_);if(!errors.empty())throw std::runtime_error("document contract: "+errors.front().message);
    (void)math_formulas(d.root);
    return d;
}
Result Compiler::compile(std::string_view source,const Options& opts,std::string file){
    Result r;
    try {
        if (opts.format==Format::tex_format) {
            parse_document(source,file,opts,&r.bytes);
            return r;
        }
        r.document=parse_document(source,file,opts);
        if(r.document.language=="en"&&opts.language!="en")r.document.language=opts.language;
        if(!safe_name(r.document.language))throw std::runtime_error("invalid document language");
        if (!plain_tex_ || !r.document.root.children.empty() ||
            (opts.format!=Format::pdf && opts.format!=Format::postscript && opts.format!=Format::dvi))
            r.bytes=render(r.document,opts,&r.pages);
    } catch (const SourceError& e) {
        r.error=(file.empty()?"input":file)+":"+std::to_string(e.offset)+": "+e.what();
    } catch (const std::exception& e) {
        r.error=(file.empty()?"input":file)+": "+e.what();
    }
    return r;
}
void write_atomic(const std::string& path,std::string_view bytes){
    namespace fs=std::filesystem;
    if(path.empty())throw std::invalid_argument("empty output path");
    std::string temp=path+".tmp.XXXXXX";std::vector<char> name(temp.begin(),temp.end());name.push_back(0);
    int fd=mkstemp(name.data());if(fd<0)throw std::runtime_error("cannot create output: "+std::string(std::strerror(errno)));
    try{size_t at=0;while(at<bytes.size()){auto n=::write(fd,bytes.data()+at,std::min<size_t>(bytes.size()-at,1<<20));if(n<0&&errno==EINTR)continue;if(n<=0)throw std::runtime_error("output write failed");at+=size_t(n);}
        if(::close(fd)<0){fd=-1;throw std::runtime_error("output close failed");}fd=-1;fs::rename(name.data(),path);
    }catch(...){if(fd>=0)::close(fd);::unlink(name.data());throw;}
}
}
