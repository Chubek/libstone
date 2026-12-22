#include <quoinstone/latex.hpp>
namespace quoinstone::latex {
namespace m=firestone::meta;
using document::Syntax;
void install(tex::Engine& e){
    e.enable_format_declarations();
    for(auto [name,node]:std::map<std::string,std::string>{{"textbf","strong"},{"textit","em"},{"emph","em"},{"texttt","mono"},{"underline","underline"},{"section","h1"},{"chapter","h1"},{"subsection","h2"},{"subsubsection","h3"},{"textsuperscript","sup"},{"textsubscript","sub"}})
        e.define_node(name,node,1);
    for(auto name:{"title","author","date","language","label","ref","url","footnote","cite"})e.define_node(name,name,1);
    e.define_node("href","href",2);
    e.define_node("item","item-marker",0);
    e.define_node("maketitle","maketitle",0);
    e.define_node("tableofcontents","toc",0);
    e.define_node("clearpage","pagebreak",0);
    for(auto [name,node]:std::map<std::string,std::string>{{"document","group"},{"itemize","ul"},{"enumerate","ol"},{"quote","blockquote"},{"center","center"},{"equation","displaymath"},{"abstract","blockquote"}})e.register_environment(name,node);
    for(auto name:{"article","book","report"})e.register_class(name,m::MetaClass(Syntax::identifier(name),{{Syntax::identifier("fontsize"),Syntax::atom("11")},{Syntax::identifier("papersize"),Syntax::atom("letter")}}));
    e.set_default_class("article");
    for(auto name:{"amsmath","amssymb","hyperref"})e.register_package(name,[](tex::Engine&){});
}
}
