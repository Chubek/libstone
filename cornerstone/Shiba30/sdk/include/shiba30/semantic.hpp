#pragma once
#include <sstream>
#include <set>
#include <shiba30/declarations.hpp>
#include <shiba30/diagnostics.hpp>
#include <shiba30/symbols.hpp>
#include <shiba30_diag.h>

namespace shiba30 {
struct semantic_type_fact {
    string spelling;
    unsigned pointers = 0;
    bool is_unsigned = false, read_only = false;
    std::optional<size_t> extent;
    c_type scalar_projection() const {
        std::istringstream input(spelling);
        std::vector<string> words;
        for(string word;input>>word;) words.push_back(std::move(word));
        auto type=builtin_type(words);
        if(!type.known())return {};
        type.pointers=pointers; type.is_unsigned=is_unsigned;
        type.read_only=read_only; type.extent=extent;
        return type;
    }
};
// Immutable snapshot of the same provider result used by the native frontend.
// A syntax-only session can explicitly request semantic analysis by constructing
// this object. Failed analysis retains the syntax and partial facts in that
// context when sh_semantic_analyze is called separately.
class semantic_model {
    syntax_snapshot tree;
    symbol_table table;
    std::map<sh_id,semantic_type_fact> types;
    std::map<sh_id,std::vector<string>> visible;
    std::vector<diagnostic> messages;
    sh_semantic_state state=SH_SEMANTIC_NOT_RUN;
    uint64_t revision=0;
    static translation analyzed(translation t) {
        auto ctx=t.native();
        auto previous=sh_semantic_status(ctx);
        if(previous==SH_SEMANTIC_NOT_RUN || previous==SH_SEMANTIC_STALE)
            sh_semantic_analyze(ctx);
        return t;
    }
public:
    explicit semantic_model(translation t, string filename="<input>") :tree(analyzed(t)) {
        auto ctx=t.native();
        state=sh_semantic_status(ctx);
        // The global lookup view retains only file-scope ordinary names.
        // Resolved reference/declaration identities below come directly from
        // the provider, including shadowed declarations in nested scopes.
        std::set<sh_id> globals;
        for(auto id:tree.get(tree.root()).children) {
            if(tree.get(id).kind=="function")globals.insert(id);
            if(tree.get(id).kind=="declaration" || tree.get(id).kind=="typedef")
                for(auto child:tree.get(id).children)
                    if(tree.get(child).kind=="binding")globals.insert(child);
        }
        revision=sh_semantic_revision(ctx);
        for(sh_id id=0;id<t.count();++id) {
            sh_semantic_type type{};
            if(sh_semantic_type_at(ctx,id,&type)) {
                types.emplace(id,semantic_type_fact{type.spelling,type.pointers,type.is_unsigned!=0,
                    type.read_only!=0,type.has_extent?std::optional<size_t>(type.extent):std::nullopt});
            }
            auto decl=sh_semantic_declaration(ctx,id);
            if(decl!=SH_NONE) {
                if(decl==id && globals.contains(id) && !tree.get(id).text.empty()) table.define(tree.get(id).text,id);
                table.bind_resolved(id,decl);
            }
            for(size_t n=0;n<sh_semantic_visible_count(ctx,id);++n)
                if(auto name=sh_semantic_visible_at(ctx,id,n))visible[id].emplace_back(name);
        }
        for(size_t i=0;i<sh_diag_count(ctx);++i) {
            sh_diag_record r{};
            if(!sh_diag_at(ctx,i,&r))continue;
            messages.push_back({r.severity>=SH_DIAG_ERROR?severity::failure:
                r.severity==SH_DIAG_WARNING?severity::warning:severity::note,
                r.code?r.code:"",r.message?r.message:"",
                {r.file?r.file:filename,r.begin,r.end}});
        }
    }
    sh_semantic_state status() const { return state; }
    uint64_t source_revision() const { return revision; }
    const syntax_snapshot& syntax() const {return tree;}
    const symbol_table& symbols() const {return table;}
    const semantic_type_fact* type_fact(sh_id id) const {
        auto p=types.find(id);return p==types.end()?nullptr:&p->second;
    }
    c_type type_of(sh_id id) const {
        auto p=type_fact(id);return p?p->scalar_projection():c_type{};
    }
    std::vector<string> visible_names(sh_id id) const {
        auto it=visible.find(id);return it==visible.end()?std::vector<string>{}:it->second;
    }
    auto functions() const {return tree.functions();}
    auto references_to(sh_id id) const {return table.references_to(id);}
    const auto& diagnostics() const {return messages;}
};
} // namespace shiba30
