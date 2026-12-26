#include <quoinstone/latex.hpp>
namespace quoinstone::latex {
namespace m=firestone::meta;
using document::Syntax;
void install(tex::Engine& e){
    e.use_etex(false);
    e.enable_format_declarations();
    for(auto [name,node]:std::map<std::string,std::string>{{"textbf","strong"},{"textit","em"},{"emph","em"},{"texttt","mono"},{"underline","underline"},{"section","h1"},{"chapter","h1"},{"subsection","h2"},{"subsubsection","h3"},{"textsuperscript","sup"},{"textsubscript","sub"}})
        e.define_node(name,node,1);
    for(auto name:{"title","author","date","language","label","ref","url","footnote","cite"})e.define_node(name,name,1);
    e.define_node("href","href",2);
    e.define_node("item","item-marker",0);
    e.define_node("maketitle","maketitle",0);
    e.define_node("tableofcontents","toc",0);
    e.define_node("clearpage","pagebreak",0);
    e.define_node("newline","break",0);
    // Equation numbering, display style selection, and class-specific
    // typography are not represented by the public document tree.
    for(auto [name,node]:std::map<std::string,std::string>{{"document","group"},{"itemize","ul"},{"enumerate","ol"},{"quote","blockquote"},{"quotation","blockquote"},{"center","center"},{"math","math"},{"displaymath","displaymath"},{"equation","displaymath"},{"abstract","blockquote"}})e.register_environment(name,node);
    // These are layout profiles, not full LaTeX classes: all three currently
    // share 11pt/letter defaults and the same heading numbering. The compiler
    // accepts only 10pt/11pt/12pt and a4paper/letterpaper class options.
    for(auto name:{"article","book","report"})e.register_class(name,m::MetaClass(Syntax::identifier(name),{{Syntax::identifier("fontsize"),Syntax::atom("11")},{Syntax::identifier("papersize"),Syntax::atom("letter")}}));
    e.set_default_class("article");
    // The supported package subsets are deliberately small: commands whose
    // semantics cannot be represented by the public document tree remain
    // undefined instead of silently pretending to implement them. External
    // .sty and .cls files use the supported TeX subset, not full LaTeX;
    // package options remain unsupported.
    e.register_package("amsmath",[](tex::Engine& session){
        // All three fraction commands produce the same semantic fraction;
        // the renderer does not distinguish display and text math styles.
        session.define_node("dfrac","frac",2);
        session.define_node("tfrac","frac",2);
        session.define("binom",2,[](const Syntax& s,m::ExpansionContext&)->std::optional<Syntax>{
            return Syntax::form("group",{
                Syntax::form("left-fence",{Syntax::atom("(")}),
                s.children.at(0),Syntax::form("atop"),s.children.at(1),
                Syntax::form("right-fence",{Syntax::atom(")")})});
        });
    });
    e.register_package("amssymb",[](tex::Engine& session){
        session.define("varnothing",0,[](const Syntax&,m::ExpansionContext&)->std::optional<Syntax>{
            return Syntax::atom("∅");
        });
    });
    // Reuse the shared reference table to resolve heading titles, including
    // forward references, into the existing hyperlink node.
    e.register_package("hyperref",[](tex::Engine& session){
        session.define_node("nameref","nameref",1);
    });
    // Deliberately section-based index: page numbers require a later layout
    // pass. Entries are collected once from expanded semantic syntax.
    e.register_package("makeidx",[](tex::Engine& session){
        session.define("makeindex",0,[](const Syntax&,m::ExpansionContext&)->std::optional<Syntax>{
            return Syntax::form("group");
        });
        session.define_node("index","index-entry",1);
        session.define_node("printindex","print-index",0);
    });
}
}
