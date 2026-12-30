#include <kernir/backend.hpp>
#include "Amalgam8Base.hpp"
#include <charconv>
#include <set>
namespace am8::kernir {
namespace {
struct Lower {
    const Module& m;
    am8::Span span(const Node& n) const {
        return {n.origin.file,n.origin.begin,n.origin.end,n.origin.line,1};
    }
    am8::Syntax atom(std::string text,const Node& n,bool quoted=false) const {
        return {true,std::move(text),{},quoted,span(n),{},{}};
    }
    am8::Syntax list(std::vector<am8::Syntax> items,const Node& n) const {
        return {false,{},std::move(items),false,span(n),{},{}};
    }
    [[noreturn]] void reject(const Node& n) const {
        throw Error("AMIR semantic subset does not support "+n.kind+" at "+n.origin.file+":"+std::to_string(n.origin.line));
    }
    am8::Syntax scalar(const Json& type,const Node& n) const {
        if(type.is_null()||type.value("pointers",1u)!=0||type.value("has_extent",false))reject(n);
        auto s=type.value("spelling",std::string{});
        static const std::set<std::string> supported={"int","unsigned int","long","unsigned long","long long","unsigned long long","void"};
        if(!supported.contains(s))reject(n);
        return atom(s,n,s.find(' ')!=s.npos);
    }
    am8::Syntax expr(std::uint32_t id,const std::set<std::int64_t>& allowed) const {
        const auto& n=m.nodes[id];
        if(n.kind=="group"&&n.children.size()==1)return expr(n.children[0],allowed);
        if(n.kind=="identifier"&&allowed.contains(n.declaration)&&identifier(n.text))return atom(n.text,n);
        if(n.kind=="number") {
            unsigned long long value=0; auto r=std::from_chars(n.text.data(),n.text.data()+n.text.size(),value);
            if(r.ec==std::errc{}&&r.ptr==n.text.data()+n.text.size()&&value<=2147483647ULL)return atom(n.text,n);
        }
        if(n.kind=="binary"&&n.children.size()==2) {
            static const std::set<std::string> ops={"+","-","*","/","%","<",">","<=",">=","==","!=","&&","||","&","|","^","<<",">>"};
            if(ops.contains(n.text))return list({atom(n.text,n),expr(n.children[0],allowed),expr(n.children[1],allowed)},n);
        }
        if(n.kind=="unary"&&n.children.size()==1&&(n.text=="-"||n.text=="+"||n.text=="!"||n.text=="~"))
            return list({atom(n.text,n),expr(n.children[0],allowed)},n);
        reject(n);
    }
    am8::Syntax statement(std::uint32_t id,const std::set<std::int64_t>& allowed) const {
        const auto& n=m.nodes[id];
        if(n.kind=="compound") {
            std::vector<am8::Syntax> items{atom("block",n)};
            for(auto c:n.children)items.push_back(statement(c,allowed));
            return list(std::move(items),n);
        }
        if(n.kind=="return"&&n.children.size()<=1) {
            std::vector<am8::Syntax> items{atom("return",n)};
            if(!n.children.empty())items.push_back(expr(n.children[0],allowed));
            return list(std::move(items),n);
        }
        if(n.kind=="if"&&(n.children.size()==2||n.children.size()==3)) {
            std::vector<am8::Syntax> items{atom("if",n),expr(n.children[0],allowed),statement(n.children[1],allowed)};
            if(n.children.size()==3)items.push_back(statement(n.children[2],allowed));
            return list(std::move(items),n);
        }
        reject(n);
    }
    std::vector<am8::Syntax> functions() const {
        std::vector<am8::Syntax> out;
        for(const auto& e:m.exports) {
            const auto& n=m.nodes[e.node];
            if(!e.definition||e.variadic||e.call_abi!="c-default"||n.kind!="function"||n.text!=e.name)reject(n);
            std::uint32_t body=UINT32_MAX,decl=UINT32_MAX;
            for(auto c:n.children) {
                if(m.nodes[c].kind=="compound")body=c;
                if(m.nodes[c].kind=="declarator")decl=c;
            }
            if(body==UINT32_MAX||decl==UINT32_MAX)reject(n);
            std::set<std::int64_t> allowed;
            for(auto c:m.nodes[decl].children)if(m.nodes[c].kind=="parameters")
                for(auto a:m.nodes[c].children)if(m.nodes[a].kind=="parameter"&&!m.nodes[a].text.empty()) {
                    const auto index=allowed.size();
                    if(index>=e.parameters.size()||m.nodes[a].text!=e.parameters[index].name||
                       m.nodes[a].type!=e.parameters[index].type)reject(m.nodes[a]);
                    allowed.insert(a);
                }
            if(allowed.size()!=e.parameters.size())reject(n);
            std::vector<am8::Syntax> args;
            for(const auto& p:e.parameters) {
                if(!identifier(p.name))reject(n);
                args.push_back(list({scalar(p.type,n),atom(p.name,n)},n));
            }
            out.push_back(list({atom("fn",n),scalar(n.type,n),atom(e.name,n),
                list(std::move(args),n),statement(body,allowed)},n));
        }
        if(out.empty())throw Error("no functions eligible for AMIR");
        return out;
    }
};
} // namespace
Artifact amir(const Module& m,const BackendRequest& req) {
    verify(m);
    if(m.evidence.value("semantic_status",std::string{})!="checked")
        throw Error("AMIR requires checked frontend semantics");
    Lower lower{m}; const auto& root=m.nodes[m.root];
    std::vector<am8::Syntax> forms;
    if(req.allow_opaque) {
        forms.push_back(lower.list({lower.atom("c",root),lower.atom(m.prepared,root,true)},root));
    }else forms=lower.functions();
    // Register the actual Amalgam8 native-form SDK, then pass the generated
    // structured declarations through the ordinary compiler checking pipeline.
    am8::Options options;
    options.native.add(am8::NativeForm{
        .name="kernir",.min_arity=0,.max_arity=0,.validate={},
        .lower=[forms=std::move(forms)](const am8::Syntax&){return forms;},
        .capabilities={req.allow_opaque?"trusted-opaque-c":"c11-scalar-kernir"}
    });
    auto syntax=am8::parse("(library KernIR (native kernir) (kernir))",m.filename,options.limits);
    auto unit=am8::lower_checked(am8::load(std::move(syntax),".",options.limits),options);
    return {"application/json",am8::amir::serialize(unit)};
}
Artifact c_source(const Module& m,const BackendRequest&) {
    verify(m);
    if(m.evidence.value("prepared_sha256",std::string{})!=sha256(m.prepared))
        throw Error("prepared-source digest mismatch");
    return {"text/x-c",m.prepared};
}
void Registry::add(std::string name,Backend fn) {
    if(name.empty()||!fn||!backends_.emplace(std::move(name),std::move(fn)).second)throw Error("invalid or duplicate backend");
}
std::vector<std::string> Registry::names()const {
    std::vector<std::string> out;for(auto& [n,_]:backends_)out.push_back(n);return out;
}
Artifact Registry::emit(std::string_view name,const Module& m,const BackendRequest& r)const {
    verify(m); auto i=backends_.find(std::string(name)); if(i==backends_.end())throw Error("unknown KernIR backend");
    return i->second(m,r);
}
} // namespace am8::kernir
