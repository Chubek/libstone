#include <quoinstone/latex.hpp>
#include <quoinstone/math.hpp>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
using namespace quoinstone::document;
namespace m=firestone::meta;
static void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static std::string compile(Compiler& c,std::string_view s,Format f=Format::text){
    Options o;o.format=f;
    auto r=c.compile(s,o);
    if(!r)throw std::runtime_error(r.error);
    return r.bytes;
}
static void rejects(Compiler& c,std::string_view s){
    Options o;o.format=Format::html;
    check(!c.compile(s,o),"invalid input succeeded");
}
int main(){
    try{
        Compiler c=quoinstone::latex::make_engine();
        auto plain=quoinstone::tex::make_engine();
        check(compile(plain,R"(\qdef{saved}{\qtext{private}}\qeval{\qvar{saved}})").find("private")!=std::string::npos,"function definition");
        rejects(plain,R"(\qeval{\qvar{saved}})");
        rejects(plain,R"(\section{unavailable})");
        check(compile(plain,R"(before $x$ after)",Format::html).find("before <math")!=std::string::npos,"inline math whitespace");
        auto mml=compile(plain,R"($a+x_1^2+{1\over 2}+\sqrt{y}$)",Format::mathml);
        check(mml.find("<msubsup>")!=mml.npos&&mml.find("<mfrac>")!=mml.npos&&mml.find("<msqrt>")!=mml.npos,"math tree");
        check(mml.find("<mi>x</mi>")!=mml.npos,"script atom");
        auto fences=compile(plain,R"($\left(\sqrt[3]{\frac{x}{y}}\right)^2$)",Format::mathml);
        check(fences.find("<mroot>")!=fences.npos&&fences.find("stretchy=\"true\"")!=fences.npos,"indexed roots and scalable fences");
        rejects(plain,R"($\left(x$)");rejects(plain,R"($x\right)$)");
        rejects(plain,R"($x^2^3$)");rejects(plain,R"($^2$)");
        auto d=plain.parse(R"($\frac{a}{b}$)");
        Options options;auto display=layout(d,options);
        auto& line=display.pages.at(0).lines.at(0);
        check(!line.rules.empty(),"fraction rule");
        std::vector<double> ys;for(auto& run:line.runs)for(auto& glyph:run.glyphs)ys.push_back(glyph.y);
        check(ys.size()>=2&&ys[0]>ys[1],"fraction vertical placement");
        auto fs=math_formulas(d.root);
        auto encoded=quoinstone::postscript::math::encode_comments(fs);
        check(quoinstone::postscript::math::mathml_document(fs)==quoinstone::postscript::math::mathml_document(quoinstone::postscript::math::decode_comments(encoded)),"QuoinPS semantic roundtrip");
        auto t=compile(c,R"(\def\pair#1,#2;{#2 and #1}\pair red,blue;)");
        check(t.find("blue and red")!=t.npos,"delimited arguments");
        t=compile(c,R"(\def\x{outer}{\def\x{inner}\x} \x {\gdef\x{global}} \x)");
        check(t.find("inner outer global")!=t.npos,"local and global scopes");
        t=compile(c,R"(\def\x{old}\edef\y{\x}\def\x{new}\y/\x)");
        check(t.find("old/new")!=t.npos,"eager expansion");
        t=compile(c,R"(\newcommand{\foo}[1]{\textbf{#1}}\foo{bold})",Format::html);
        check(t.find("<strong>bold</strong>")!=t.npos,"structural macro");
        t=compile(c,R"(\count0=2 \advance\count0 by 3 \the\count0;\ifnum 2<3 yes\else no\fi)");
        check(t.find("5;yes")!=t.npos,"count and conditional");
        t=compile(c,R"(\catcode`@=11 \def\foo@bar{active}\foo@bar)");
        check(t.find("active")!=t.npos,"category codes");
        t=compile(c,R"(\def\ab{dynamic}\csname ab\endcsname)");
        check(t.find("dynamic")!=t.npos,"csname");
        t=compile(c,R"(\let\b=\textbf \b{bold})",Format::html);
        check(t.find("<strong>bold</strong>")!=t.npos,"structural alias");
        t=compile(c,R"(\documentclass[12pt,a4paper]{article}\title{Demo}\tableofcontents\section{One}\label{one}See \ref{one}. \begin{itemize}\item first\item second\end{itemize} $x^2+\frac{1}{2}$)",Format::html);
        check(t.find("href=\"#one\"")!=t.npos,"reference");
        check(t.find("<li>")!=t.npos&&t.find("<msup>")!=t.npos&&t.find("<mfrac>")!=t.npos,"list and math");
        c.define_extension("note",1,[](const m::Syntax& s,m::ExpansionContext&)->std::optional<m::Syntax>{return m::Syntax::form("em",s.children);});
        check(compile(c,R"(\note{extension})",Format::html).find("<em>extension</em>")!=t.npos,"AST extension");
        c.register_package("demo",[](Compiler& session){
            session.define("demo",0,[](const m::Syntax&,m::ExpansionContext&)->std::optional<m::Syntax>{return m::Syntax::atom("package body");});
        });
        check(compile(c,R"(\usepackage{demo}\demo)").find("package body")!=t.npos,"package");
        rejects(c,R"(\demo)");
        c.ppx().add([](m::Syntax s,m::ExpansionContext& ctx){check(ctx.stage==1,"PPX stage");s.children.push_back(m::Syntax::atom(" PPX"));return s;});
        check(compile(c,"hello").find("PPX")!=t.npos,"PPX");
        c.register_script("testscript",[](std::string_view s){return std::string(s);});
        check(compile(c,R"(\testscript{script result})").find("script result")!=t.npos,"host script");
        rejects(c,R"(\unknown)");rejects(c,"{bad");rejects(c,"$x\\)");rejects(c,R"(\ref{missing})");
        rejects(c,R"(\def\loop{\loop}\loop)");rejects(c,R"(\def\foo#1{#1}\edef\x{\foo})");
        rejects(c,R"(\usepackage{missing})");rejects(c,R"(\usepackage[bad]{amsmath})");
        rejects(c,std::string("\xC0\x80",2));
        rejects(c,R"(\quoinccamr{return 1})");
        std::string deep;for(int i=0;i<200;++i)deep+="\\textbf ";deep+="text";rejects(c,deep);
        std::cout<<"document tests passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
