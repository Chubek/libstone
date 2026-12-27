#ifndef SHIBA30_FRONTEND_HYGIENE_HPP
#define SHIBA30_FRONTEND_HYGIENE_HPP
#include <shiba30_semantic.h>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
namespace shiba30::frontend {
/* Guard a binding-aware transformation after initial semantic checking.
   The language's semantic model defines reference and declaration identity;
   names are NOT compared. Take the snapshot and verify within a single
   translation, after the frontend has rerun its semantic provider. */
class binding_hygiene {
    const sh_context* context_;
    std::string source_;
    std::map<sh_id,sh_id> old_bindings_, replacements_, introduced_;
    std::set<sh_id> old_live_, replacement_targets_, dropped_;
    static void need(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
    static std::string source(const sh_context* c){
        need(c!=nullptr,"null binding hygiene context");
        std::size_t n=0;const char* s=sh_source(c,&n);
        need(s||!n,"invalid prepared source");return std::string(s?s:"",n);
    }
    static std::set<sh_id> reachable(const sh_context* c){
        need(c&&sh_semantic_status(c)==SH_SEMANTIC_CHECKED,
             "binding hygiene requires checked language semantics");
        std::set<sh_id> seen;std::vector<sh_id> todo{sh_root(c,SH_AST)};
        while(!todo.empty()){
            auto id=todo.back();todo.pop_back();sh_node n{};
            need(id!=SH_NONE&&seen.size()<1000000&&seen.insert(id).second&&
                 sh_get(c,SH_AST,id,&n),"binding hygiene requires an owned AST tree");
            for(std::size_t i=0;i<n.count;++i)todo.push_back(n.children[i]);
        }
        return seen;
    }
    sh_id mapped(sh_id id)const{
        auto it=replacements_.find(id);return it==replacements_.end()?id:it->second;
    }
public:
    explicit binding_hygiene(const sh_context* c):context_(c),source_(source(c)){
        old_live_=reachable(c);
        for(auto id:old_live_){
            auto decl=sh_semantic_declaration(c,id);
            if(decl!=SH_NONE){
                need(old_live_.count(decl)!=0,"binding points outside the checked AST");
                old_bindings_.emplace(id,decl);
            }
        }
    }
    // A structural clone with a fresh arena ID may replace its old identity.
    // The old identity must disappear and the replacement must be reachable.
    // Map declarations AND references that move. Additional clones of
    // references should be declared with introduce().
    void replace_identity(sh_id previous,sh_id replacement){
        need(old_live_.count(previous)&&replacement!=SH_NONE&&previous!=replacement&&
             !old_live_.count(replacement)&&!dropped_.count(previous)&&
             !replacements_.count(previous)&&!replacement_targets_.count(replacement),
              "invalid or duplicate hygiene replacement");
        replacements_.emplace(previous,replacement);
        replacement_targets_.insert(replacement);
    }
    // Explicitly acknowledge references removed by a transformation.
    void drop_reference(sh_id previous){
        need(old_bindings_.count(previous)&&!replacements_.count(previous)&&dropped_.insert(previous).second,
             "invalid or repeated dropped reference");
    }
    // Specify the binder a generated reference must actually resolve to.
    void introduce(sh_id reference,sh_id expected_declaration){
        need(reference!=SH_NONE&&expected_declaration!=SH_NONE&&
             introduced_.emplace(reference,expected_declaration).second,
             "invalid or duplicate introduced reference");
    }
    void verify(const sh_context* c)const{
        need(c==context_&&source(c)==source_,"binding hygiene cannot cross source snapshots");
        auto live=reachable(c);
        for(auto [previous,replacement]:replacements_)
            need(!live.count(previous)&&live.count(replacement),
                 "hygiene replacement must replace its original identity");
        std::map<sh_id,sh_id> expected;
        auto add=[&](sh_id r,sh_id d){
            need(live.count(r)&&live.count(d)&&expected.emplace(r,d).second,
                 "missing or duplicate hygiene identity");
        };
        for(auto [r,d]:old_bindings_){
            if(dropped_.count(r)){
                need(!live.count(r),"declared removed reference still present");
                continue;
            }
            add(mapped(r),mapped(d));
        }
        for(auto [r,d]:introduced_)add(r,d);
        for(auto id:live){
            auto actual=sh_semantic_declaration(c,id);
            auto it=expected.find(id);
            if(it==expected.end()){
                need(actual==SH_NONE,"unexpected binding after hygienic transformation");
            }else{
                need(actual==it->second,"hygiene violation: reference changed declaration identity");
            }
        }
    }
    const std::map<sh_id,sh_id>& bindings()const noexcept{return old_bindings_;}
};
}
#endif
