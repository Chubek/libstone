#include "../provider_internal.hpp"
#include <tria_embed.h>
#include <memory>

namespace shiba30::frontend {
provider_install tria_parser(std::string name,std::string grammar,std::string start,
                             provider_limits limits) {
    detail::check_limits(limits);
    detail::check_name(name);
    detail::require(!detail::has_nul(grammar) && !detail::has_nul(start) &&
                    grammar.size() <= limits.input_bytes,"invalid Tria grammar source");
    tr_error e{};
    auto compiled=std::shared_ptr<tr_grammar>(tr_compile(grammar.c_str(),&e),tr_free);
    if (!compiled)
        throw std::invalid_argument("Tria grammar "+std::to_string(e.line)+":"+
            std::to_string(e.column)+": "+e.message);
    return detail::installer(std::move(name),limits,
        [compiled,start=std::move(start)](std::string_view input,const provider_limits& limits) {
            tr_error error{};
            std::unique_ptr<tr_document,decltype(&tr_document_free)> doc(
                tr_document_parse(compiled.get(),start.empty()?nullptr:start.c_str(),
                                  input.data(),input.size(),&error),tr_document_free);
            if (!doc)
                throw detail::parse_error("Tria: "+std::string(error.message)+
                    " (prepared byte "+std::to_string(error.offset)+")",error.offset);
            const auto *raw=tr_document_tree(doc.get());
            detail::require(raw && raw->nodes && raw->count && raw->count<=limits.nodes,
                            "Tria tree node limit exceeded");
            detail::require(raw->nodes[0].next==raw->count,"invalid Tria root");
            detail::tree t;
            t.reserve(raw->count);
            // Preorder -> postorder (children before parent). Iterative frames
            // retain source sibling order, not reversed preorder order.
            struct frame { std::size_t index,next; std::vector<std::size_t> children; };
            std::vector<frame> frames{{0,1,{}}};
            std::size_t text_total=0;
            while (!frames.empty()) {
                auto &f=frames.back(); const auto &n=raw->nodes[f.index];
                detail::require(n.name && n.begin<=n.end && n.end<=input.size() &&
                    n.next>f.index && n.next<=raw->count,"invalid Tria node");
                detail::require(frames.size()<=limits.depth,"Tria projection depth exceeded");
                if (f.next<n.next) {
                    const auto child=f.next;
                    const auto &c=raw->nodes[child];
                    detail::require(c.next>child && c.next<=n.next,"invalid Tria subtree");
                    f.next=c.next;
                    frames.push_back({child,child+1,{}});
                    continue;
                }
                std::string value;
                if (f.children.empty()) {
                    auto part=input.substr(n.begin,n.end-n.begin);
                    detail::require(part.size()<=limits.output_bytes-text_total,"Tria text limit exceeded");
                    text_total+=part.size();value=part;
                }
                auto id=t.size();
                t.push_back({n.name,std::move(value),n.begin,n.end,std::move(f.children)});
                frames.pop_back();
                if (!frames.empty()) frames.back().children.push_back(id);
            }
            // Preserve every prepared source byte. Tria captures named rules,
            // not unnamed literals, trivia or punctuation; insert explicit raw
            // gap leaves between captures without changing the AST.
            detail::tree cst;
            std::vector<std::size_t> ids(t.size());
            std::size_t cst_bytes=0;
            auto append=[&](detail::node n){
                detail::require(cst.size()<limits.nodes,"Tria CST node limit exceeded");
                detail::require(n.text.size()<=limits.output_bytes-cst_bytes,"Tria CST text limit exceeded");
                cst_bytes+=n.text.size();auto id=cst.size();cst.push_back(std::move(n));return id;
            };
            auto raw_leaf=[&](std::size_t begin,std::size_t end){
                return append({"tria.raw",std::string(input.substr(begin,end-begin)),begin,end,{}});
            };
            for(std::size_t i=0;i<t.size();++i){
                const auto& n=t[i];
                detail::node concrete{n.kind,n.children.empty()?n.text:std::string{},n.begin,n.end,{}};
                if(!n.children.empty()){
                    auto p=n.begin;
                    for(auto child:n.children){
                        const auto& c=t[child];
                        detail::require(p<=c.begin&&c.end<=n.end,"overlapping Tria captures");
                        if(p<c.begin)concrete.children.push_back(raw_leaf(p,c.begin));
                        concrete.children.push_back(ids[child]);p=c.end;
                    }
                    if(p<n.end)concrete.children.push_back(raw_leaf(p,n.end));
                }
                ids[i]=append(std::move(concrete));
            }
            detail::require(cst.back().begin==0&&cst.back().end==input.size(),
                            "Tria root must cover the entire prepared input");
            return detail::parsed_trees{std::move(t),std::move(cst)};
        });
}
}
