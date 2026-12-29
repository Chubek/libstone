#include "consolidation.hpp"
#include "../extensions/crossref.h"
#include "../extensions/index.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <stdexcept>
#include <string_view>

namespace quoinstone::document::detail {
namespace {
std::string content(const DocumentNode &n){
    // These commands carry arguments, but do not contribute visible text.
    if(n.kind=="label"||n.kind=="index-entry")return {};
    if(n.kind=="text"||(n.kind=="ref"&&n.children.empty()))return n.text;
    std::string value;
    for(const auto &c:n.children)value+=content(c);
    return value;
}
std::string trim(std::string value){
    auto first=value.find_first_not_of(" \r\n\t");
    if(first==value.npos)return {};
    return value.substr(first,value.find_last_not_of(" \r\n\t")-first+1);
}
bool safe_name(const std::string &name){
    return !name.empty()&&name.size()<=128&&std::all_of(name.begin(),name.end(),
        [](unsigned char ch){return std::isalnum(ch)||ch=='-'||ch=='_'||ch==':'||ch=='.';});
}
}

void resolve_extensions(Document &d){
    quotex::CrossrefExtension references;
    std::map<std::string,std::string_view> reference_types;
    auto define_reference=[&](const std::string& key,const std::string& number,
                              const std::string& title,std::string_view type){
        references.define_label(key,number);
        references.define_title(key,title);
        reference_types.emplace(key,type);
    };
    quotex::IndexExtension index;
    // The modern renderer already owns heading anchors, numbering, and
    // links. Share the legacy reference table and ordered index entries,
    // not its auxiliary files, source parser, or rendering routines.
    std::vector<std::pair<std::string,std::string>> headings;
    constexpr std::array heading_kinds{"h1","h2","h3"};
    constexpr std::array heading_counters{"section","subsection","subsubsection"};
    std::array<unsigned,heading_kinds.size()> counters{};
    auto heading_number=[&](size_t level){
        std::string result=std::to_string(counters[0]);
        for(size_t i=1;i<level;++i)result+="."+std::to_string(counters[i]);
        return result;
    };
    std::string number,title;
    std::string_view heading_type;
    unsigned equation=0;
    size_t equation_within=0;
    auto number_equation=[&](DocumentNode& target,bool automatic,bool allow_metadata){
        std::vector<std::string> labels;std::string tag;bool suppress=false;
        auto extract=[&](auto&& self,DocumentNode& current)->void{
            if(current.kind=="math-table")return; // nested table has its own row scope
            std::vector<DocumentNode> kept;
            for(auto& child:current.children){
                if(child.kind=="label"){
                    if(!allow_metadata)throw std::runtime_error("equation labels require a numbered display");
                    std::string key;for(auto& arg:child.children)key+=content(arg);key=trim(key);
                    if(!safe_name(key))throw std::runtime_error("invalid equation label "+key);
                    labels.push_back(key);
                }else if(child.kind=="math-tag"){
                    if(!allow_metadata||!tag.empty())throw std::runtime_error("duplicate or misplaced equation tag");
                    tag=trim(content(child));if(tag.empty()||tag.size()>128)throw std::runtime_error("invalid equation tag");
                }else if(child.kind=="math-notag"){
                    if(!allow_metadata)throw std::runtime_error("misplaced equation number suppression");
                    suppress=true;
                }else{self(self,child);kept.push_back(std::move(child));}
            }
            current.children=std::move(kept);
        };
        extract(extract,target);
        if(suppress&&!tag.empty())throw std::runtime_error("equation tag conflicts with notag");
        if(tag.empty()&&automatic&&!suppress){
            tag=std::to_string(++equation);
            if(equation_within)tag=heading_number(equation_within)+"."+tag;
        }
        if(tag.empty()&&!labels.empty())throw std::runtime_error("label on unnumbered equation");
        if(!tag.empty())target.tags["equation-number"]=tag;
        for(const auto& key:labels){
            if(references.contains_label(key))throw std::runtime_error("duplicate equation label "+key);
            define_reference(key,tag,tag,"Equation");
            target.tags["math-anchors"]+=key+" ";
        }
    };
    auto collect=[&](auto &&self,DocumentNode &n,bool top_level)->void{
        if(n.kind=="math-numberwithin"){
            if(!top_level||n.children.size()!=2||content(n.children[0])!="equation")
                throw std::runtime_error("numberwithin requires a document-level equation counter");
            auto parent=content(n.children[1]);
            auto counter=std::find(heading_counters.begin(),heading_counters.end(),parent);
            if(counter==heading_counters.end())
                throw std::runtime_error("numberwithin requires section, subsection, or subsubsection");
            if(equation_within||equation)
                throw std::runtime_error("numberwithin must be declared once before automatic equation numbering");
            equation_within=static_cast<size_t>(counter-heading_counters.begin())+1;
            n=DocumentNode("group");
            return;
        }
        if(n.kind=="math-equation"||n.kind=="math-equation-star"){
            bool automatic=n.kind=="math-equation";n.kind="displaymath";
            number_equation(n,automatic,true);
        }else if(n.kind=="math"||n.kind=="displaymath"){
            number_equation(n,false,n.kind=="displaymath");
        }
        if(n.kind=="math-table"){
            if(n.children.size()<3)throw std::runtime_error("invalid math alignment");
            auto mode=content(n.children[1]);
            for(size_t i=2;i<n.children.size();++i)number_equation(n.children[i],mode=="numbered",mode=="numbered"||mode=="unnumbered");
        }
        const bool chapter=n.kind=="latex-chapter";
        if(chapter)n.kind="h1"; // Chapter uses the existing first-level heading layout.
        if(auto heading=std::find(heading_kinds.begin(),heading_kinds.end(),n.kind);heading!=heading_kinds.end()){
            const auto level=static_cast<size_t>(heading-heading_kinds.begin())+1;
            ++counters[level-1];
            std::fill(counters.begin()+level,counters.end(),0);
            if(level<=equation_within)equation=0;
            number=heading_number(level);
            title=content(n);
            heading_type=chapter?"chapter":heading_counters[level-1];
            n.tags["number"]=number;n.tags["id"]="heading-"+number;
            headings.emplace_back(number,title);
        }
        if(n.kind=="label"){
            std::string key;
            for(const auto &child:n.children)key+=content(child);
            key=trim(key);
            if(!safe_name(key)||number.empty()||references.contains_label(key))
                throw std::runtime_error("invalid/duplicate label "+key);
            define_reference(key,number,title,heading_type);
            n.text=key;n.children.clear();
        }
        if(n.kind=="index-entry"){
            std::string term;
            for(const auto &child:n.children)term+=content(child);
            term=trim(term);
            if(term.empty()||term.size()>1024||term.find_first_of("@|")!=term.npos)
                throw std::runtime_error("unsupported index entry syntax");
            auto separator=term.find('!');
            auto main=trim(term.substr(0,separator));
            std::string sub;
            if(separator!=term.npos)sub=trim(term.substr(separator+1));
            if(main.empty()||(separator!=term.npos&&(sub.empty()||sub.find('!')!=sub.npos)))
                throw std::runtime_error("invalid index term");
            // Section number, not a physical page number. Page-number
            // indexes require the later pagination pass to resolve anchors.
            index.add_entry(main,number.empty()?"document":"section "+number,sub);
            n=DocumentNode("group");
        }
        const bool children_top_level=top_level&&(n.kind=="document"||n.kind=="group");
        for(auto &child:n.children)self(self,child,children_top_level);
    };
    collect(collect,d.root,true);
    auto finish=[&](auto&& self,DocumentNode& n)->void{
        if(n.kind=="ref"||n.kind=="nameref"||n.kind=="eqref"||n.kind=="autoref"){
            auto key=trim(content(n));
            if(!references.contains_label(key))throw std::runtime_error("unresolved reference: "+key);
            n.text=n.kind=="nameref"?references.nameref(key):n.kind=="eqref"?"("+references.ref(key)+")":references.ref(key);
            if(n.kind=="autoref")n.text=std::string(reference_types.at(key))+" "+n.text;
            n.kind="ref";n.tags["target"]=key;n.children.clear();
        }else if(n.kind=="toc"){
            for(auto& h:headings)n.children.emplace_back("tocentry",h.second,std::vector<DocumentNode>{},
                firestone::front::Span{},firestone::front::Tags{{"number",h.first}});
        }else if(n.kind=="maketitle"){
            n.kind="titleblock";n.children={{"h1",{},{{"text",d.title}}}};
            if(!d.author.empty())n.children.emplace_back("p","",std::vector<DocumentNode>{{"text",d.author}});
        }else if(n.kind=="print-index"){
            // Render through canonical list and unnumbered heading nodes.
            auto entries=index.sorted_entries();
            entries.erase(std::unique(entries.begin(),entries.end()),entries.end());
            n=DocumentNode("group");
            n.children.emplace_back("h1","",std::vector<DocumentNode>{{"text","Index"}});
            DocumentNode list("ul");
            for(const auto &[term,location]:entries){
                list.children.emplace_back("item-marker");
                list.children.emplace_back("text",term+" — "+location);
            }
            if(!entries.empty())n.children.push_back(std::move(list));
        }else for(auto &child:n.children)self(self,child);
    };
    finish(finish,d.root);
}
}
