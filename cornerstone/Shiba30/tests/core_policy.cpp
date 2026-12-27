#include <shiba30/frontend_manifest.hpp>
#include <shiba30/frontend_providers.hpp>
#include <shiba30_policy.h>
#include <shiba30_features.h>
#include <shiba30_lua.h>
#include <cassert>
#include <cstring>
#include <memory>
#include <string>
using namespace shiba30::frontend;

static int word(sh_context* c, const sh_request* r, void*) {
    const std::string text(static_cast<const char*>(r->data),r->size);
    sh_node node{"word",text.c_str(),0,r->size,nullptr,0};
    auto id=sh_add(c,SH_AST,&node);
    return id!=SH_NONE && sh_set_root(c,SH_AST,id);
}
static int too_many(sh_context* c, const sh_request* r, void*) {
    sh_node node{"word","",0,r->size,nullptr,0};
    auto first=sh_add(c,SH_AST,&node);
    auto second=sh_add(c,SH_AST,&node);
    return first!=SH_NONE && second!=SH_NONE && sh_set_root(c,SH_AST,second);
}
static int count_write(void* opaque,const void*,size_t) {
    ++*static_cast<int*>(opaque);return 1;
}
using context=std::unique_ptr<sh_context,decltype(&sh_free)>;
context neutral() { return context(sh_new_core(),sh_free); }

int main() {
    context c=neutral();
    const auto trusted=sh_default_policy();
    auto restricted=sh_restricted_policy();
    assert(sh_policy_allows(c.get(),SH_POLICY_ALL));
    restricted.input_bytes=4;
    restricted.tree_nodes=1;
    restricted.output_bytes=16;
    assert(sh_set_policy(c.get(),&restricted));
    sh_policy p{};assert(sh_get_policy(c.get(),&p));
    assert(!p.permissions && p.input_bytes==4 && p.tree_nodes==1 && p.output_bytes==16);
    assert(!sh_policy_allows(c.get(),SH_ALLOW_SCRIPTS));
    assert(!sh_policy_allows(c.get(),SH_ALLOW_NATIVE));
    assert(!sh_set_policy(c.get(),&trusted));
    assert(!sh_load_shard(c.get(),"/not/a/native/shard"));
    assert(!sh_lua_stage(c.get(),SH_ANALYZE,"return 1"));
    assert(!sh_register(c.get(),SH_LANGUAGE,"bad",nullptr,nullptr));
    assert(sh_register(c.get(),SH_LANGUAGE,"word",word,nullptr));
    assert(sh_set_language(c.get(),"word"));
    sh_options raw{};
    assert(!sh_compile(c.get(),"hello",5,"word",&raw));
    assert(std::string(sh_error(c.get())).find("policy")!=std::string::npos);
    raw.sink="stdout";
    int writes=0;assert(sh_set_streams(c.get(),count_write,&writes,nullptr,nullptr));
    assert(!sh_compile(c.get(),"hi",2,"word",&raw));
    assert(writes==0); // Nothing reaches the sink on output-limit rejection.
    assert(sh_register(c.get(),SH_LANGUAGE,"many",too_many,nullptr));
    assert(sh_set_language(c.get(),"many"));
    raw.sink="memory";
    assert(!sh_compile(c.get(),"hi",2,"word",&raw));
    assert(std::string(sh_error(c.get())).find("policy")!=std::string::npos);

    if (sh_has_capability("parser.external")) {
        auto external=process_parser("external",{"not-executed"});
        auto denied=neutral();auto policy=sh_restricted_policy();
        assert(sh_set_policy(denied.get(),&policy));
        assert(!external(denied.get()));
        assert(std::string(sh_error(denied.get())).find("policy")!=std::string::npos);
        // Installing then narrowing cannot bypass the runtime gate.
        auto installed=neutral();assert(external(installed.get()));
        assert(sh_set_policy(installed.get(),&policy));
        assert(!sh_compile(installed.get(),"hi",2,"x",nullptr));
    }
    if (sh_has_capability("language.c23")) {
        context legacy(sh_new(),sh_free);auto denied=sh_restricted_policy();
        assert(sh_set_policy(legacy.get(),&denied));
        const char* text="#include \"does-not-exist.h\"\nint x;";
        assert(!sh_preprocess(legacy.get(),text,std::strlen(text),"policy.c",nullptr));
    }

    auto r=standard_registry();
    profile b;b.base="ShibaCore";b.name="bounded";b.abstract=true;
    b.policy=sh_restricted_policy();
    b.services[role::parser]="scheme.frontend";
    r.add_profile(std::move(b));
    profile d;d.base="bounded";d.name="safe_scheme";d.policy=trusted;
    r.add_profile(std::move(d));
    const auto resolved=r.resolve("safe_scheme");
    assert(resolved.policy && !resolved.policy->permissions);
    assert(r.compile("safe_scheme","(+ 1 2)").ok());

    // Provider metadata enforces preflight authority/version before installation.
    auto z=language_neutral_registry(); int installs=0;
    service dangerous{"test.external",role::parser,{},[&](sh_context*) {++installs;return 0;}};
    dangerous.required_permissions=SH_ALLOW_EXTERNAL;
    z.add_service(std::move(dangerous));
    profile lang;lang.base="ShibaCore";lang.name="test";lang.services[role::parser]="test.external";
    z.add_profile(std::move(lang));
    options opt;opt.policy=sh_restricted_policy();
    bool blocked=false;
    try {(void)z.compile("test","x","x",opt);}catch(const profile_error&){blocked=true;}
    assert(blocked && installs==0);
    service bad;bad.name="bad.version";bad.install=[](sh_context*){return 1;};
    bad.provider_version=SH_PROVIDER_ABI_VERSION+1;
    blocked=false;try {z.add_service(std::move(bad));}catch(const profile_error&){blocked=true;}
    assert(blocked);
}
