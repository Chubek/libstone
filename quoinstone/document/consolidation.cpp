#include "consolidation.hpp"
#include "../extensions/crossref.h"
#include "../extensions/index.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>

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
    quotex::IndexExtension index;
    // The modern renderer already owns heading anchors, numbering, and
    // links. Share the legacy reference table and ordered index entries,
    // not its auxiliary files, source parser, or rendering routines.
    std::vector<std::pair<std::string,std::string>> headings;
    unsigned a=0,b=0,c=0;
    std::string number,title;
    unsigned equation=0;
    auto number_equation=[&](DocumentNode& target,bool automatic,bool allow_metadata){
        std::vector<std::string> labels;std::string tag;bool suppress=false;
        auto extract=[&](auto&& self,DocumentNode& current)->void{
            if(current.kind=="math-table")return; // nested table has its own row scope
            std::vector<DocumentNode> kept;
            for(auto& child:current.children){
                if(child.kind=="label"){
                    if(!allow_metadata)throw std::runtime_error("equation labels require a numbered display");
                    auto key=trim(content(child)); // content(label) deliberately hides labels
                    key.clear();for(auto& arg:child.children)key+=content(arg);key=trim(key);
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
        if(tag.empty()&&automatic&&!suppress)tag=std::to_string(++equation);
        if(tag.empty()&&!labels.empty())throw std::runtime_error("label on unnumbered equation");
        if(!tag.empty())target.tags["equation-number"]=tag;
        for(const auto& key:labels){
            if(references.contains_label(key))throw std::runtime_error("duplicate equation label "+key);
            references.define_label(key,tag);references.define_title(key,tag);
            target.tags["math-anchors"]+=key+" ";
        }
    };
    auto collect=[&](auto &&self,DocumentNode &n)->void{
        if(n.kind=="math-equation"||n.kind=="math-equation-star"){
            bool automatic=n.kind=="math-equation";n.kind="displaymath";
            number_equation(n,automatic,true);
        }
        if(n.kind=="math-table"){
            if(n.children.size()<3)throw std::runtime_error("invalid math alignment");
            auto mode=content(n.children[1]);
            for(size_t i=2;i<n.children.size();++i)number_equation(n.children[i],mode=="numbered",mode!="inline");
        }
        if(n.kind=="h1"){++a;b=c=0;number=std::to_string(a);}
        else if(n.kind=="h2"){++b;c=0;number=std::to_string(a)+"."+std::to_string(b);}
        else if(n.kind=="h3"){++c;number=std::to_string(a)+"."+std::to_string(b)+"."+std::to_string(c);}
        if(n.kind=="h1"||n.kind=="h2"||n.kind=="h3"){
            title=content(n);
            n.tags["number"]=number;n.tags["id"]="heading-"+number;
            headings.emplace_back(number,title);
        }
        if(n.kind=="label"){
            std::string key;
            for(const auto &child:n.children)key+=content(child);
            key=trim(key);
            if(!safe_name(key)||number.empty()||references.contains_label(key))
                throw std::runtime_error("invalid/duplicate label "+key);
            references.define_label(key,number);
            references.define_title(key,title);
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
        for(auto &child:n.children)self(self,child);
    };
    collect(collect,d.root);
    auto finish=[&](auto&& self,DocumentNode& n)->void{
        if(n.kind=="ref"||n.kind=="nameref"||n.kind=="eqref"){
            auto key=trim(content(n));
            if(!references.contains_label(key))throw std::runtime_error("unresolved reference: "+key);
            n.text=n.kind=="nameref"?references.nameref(key):n.kind=="eqref"?"("+references.ref(key)+")":references.ref(key);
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
