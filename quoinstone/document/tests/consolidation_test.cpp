#include <quoinstone/latex.hpp>
#include "../../extensions/crossref.h"
#include "../../extensions/index.h"
#include <iostream>
#include <stdexcept>
namespace d=quoinstone::document;
static void check(bool result,const char *detail){if(!result)throw std::runtime_error(detail);}
int main(){
    try{
        // Legacy and modern users share reference/index records.
        quotex::CrossrefExtension refs;
        refs.define_label("intro","1");
        refs.define_title("intro","Introduction");
        check(refs.contains_label("intro")&&refs.ref("intro")=="1"&&
              refs.nameref("intro")=="Introduction","shared reference semantics");
        quotex::IndexExtension index;
        index.add_entry("zeta","section 2");index.add_entry("alpha","section 1");
        check(index.sorted_entries().front().first=="alpha"&&
              index.generate_index().find("alpha")<index.generate_index().find("zeta"),
              "shared ordered index");
        auto engine=quoinstone::latex::make_engine();
        d::Options options;options.format=d::Format::html;
        const auto source=R"(\documentclass{article}\usepackage{hyperref,makeidx}\makeindex
            See \nameref{second}, numbered \ref{second}.
            \section{First}\label{first}
            \index{zeta}\index{alpha!detail}\index{zeta}
            \section{Second}\label{second}\index{alpha}
            \printindex)";
        auto result=engine.compile(source,options);
        if(!result)throw std::runtime_error(result.error);
        check(result.bytes.find("href=\"#second\">Second</a>")!=std::string::npos,"forward named reference");
        check(result.bytes.find("href=\"#second\">2</a>")!=std::string::npos,"forward numeric reference");
        auto alpha=result.bytes.find("alpha — section 2");
        auto sub=result.bytes.find("alpha:detail — section 1");
        auto zeta=result.bytes.find("zeta — section 1");
        check(alpha<sub&&sub<zeta&&zeta!=result.bytes.npos,"sorted section-level index");
        check(result.bytes.find("zeta — section 1",zeta+1)==result.bytes.npos,"duplicate index entries removed");
        check(result.bytes.find("<h1>Index</h1>")!=result.bytes.npos,"index emitted through normal document blocks");
        check(!engine.compile(R"(\index{not enabled})",options),"package isolated per document");
        check(!engine.compile(R"(\usepackage{hyperref}\nameref{missing})",options),"unresolved names rejected");
        check(!engine.compile(R"(\usepackage{makeidx}\index{bad|range}\printindex)",options),"unsupported index syntax rejected");
        check(!engine.compile(R"(\section{A}\label{x}\section{B}\label{x})",options),"duplicate labels rejected");
        auto heading=engine.compile(R"(\usepackage{hyperref,makeidx}
            \tableofcontents \section{Visible\label{inside}\index{hidden}}
            \nameref{inside}\printindex)",options);
        if(!heading)throw std::runtime_error(heading.error);
        check(heading.bytes.find("href=\"#inside\">Visible</a>")!=std::string::npos,
              "heading metadata excludes invisible commands");
        check(heading.bytes.find("1 Visible</a>")!=std::string::npos,
              "table of contents excludes invisible commands");
        auto plain=quoinstone::tex::make_engine();
        check(!plain.compile(R"(\printindex)",options),"plain profile not modified");
        std::cout<<"consolidated engine tests passed\n";
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
