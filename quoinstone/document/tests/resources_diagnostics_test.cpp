#include <quoinstone/document.hpp>
#include <libdiag/FixIt.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
namespace fs=std::filesystem;
using namespace quoinstone::document;
namespace d=firestone::diag;
static void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static void write(const fs::path& path,const std::string& data){std::ofstream out(path);out<<data;if(!out)throw std::runtime_error("write fixture");}
int main(){
    char path[]="/tmp/quoin-resource-XXXXXX";
    if(!mkdtemp(path))return 1;
    struct Cleanup{fs::path p;~Cleanup(){fs::remove_all(p);}} cleanup{path};
    const fs::path root=cleanup.p/"root",outside=cleanup.p/"outside";
    fs::create_directory(root);fs::create_directory(outside);
    write(root/"main.tex",R"(\input{child.tex})");
    write(root/"child.tex","alpha");
    write(outside/"secret.tex","outside");
    Compiler c; c.define_node("hello","group",1);
    Options opts;opts.format=Format::text;
    int sinks=0;opts.diagnostic_sink=[&](const d::Diagnostic&){++sinks;};
    auto r=c.compile(R"(\input{child.tex})",opts,(root/"main.tex").string());
    check(bool(r),"valid input failed");
    check(r.bytes.find("alpha")!=std::string::npos,"include output missing");
    check(r.include_edges.size()==1&&r.include_edges[0].second==(root/"child.tex").string(),"include edge");
    check(r.document.dependencies.edges().size()==1,"dependency graph");
    check(r.sources.contains((root/"child.tex").string()),"source snapshot");
    auto& leaf=r.document.root.children.at(0).children.at(0);
    check(leaf.span.file==(root/"child.tex").string()&&leaf.span.begin==0&&leaf.span.end==5,"original leaf span");

    fs::create_symlink(outside/"secret.tex",root/"link.tex");
    r=c.compile(R"(\input{link.tex})",opts,(root/"main.tex").string());
    check(!r&&r.error.find("outside allowed roots")!=std::string::npos,"symlink escape");
    r=c.compile(R"(\input{../outside/secret.tex})",opts,(root/"main.tex").string());
    check(!r,"dot-dot escape");
    check(sinks==2,"diagnostic callback count");
    opts.resource_policy.roots={outside.string()};
    r=c.compile(R"(\input{../outside/secret.tex})",opts,(root/"main.tex").string());
    check(bool(r),"explicit roots");
    opts.resource_policy.roots={root.string()};opts.resource_policy.max_resource_bytes=2;
    r=c.compile(R"(\input{child.tex})",opts,(root/"main.tex").string());
    check(!r,"per-resource byte budget");
    opts.resource_policy.max_resource_bytes=8;opts.resource_policy.max_total_resource_bytes=8;
    r=c.compile(R"(\input{child.tex}\input{child.tex})",opts,(root/"main.tex").string());
    check(!r,"total resource byte budget");
    opts.resource_policy.max_resource_bytes=1024;opts.resource_policy.max_total_resource_bytes=1024;
    opts.resource_policy.max_include_depth=0;
    r=c.compile(R"(\input{child.tex})",opts,(root/"main.tex").string());
    check(!r,"depth budget");
    opts.resource_policy.max_include_depth=128;
    write(root/"child.tex",R"(\input{child.tex})");
    r=c.compile(R"(\input{child.tex})",opts,(root/"main.tex").string());
    check(!r&&r.error.find("recursive")!=std::string::npos,"cycle rejection");

    write(root/"child.tex",R"(\hellp{world})");
    r=c.compile(R"(\input{child.tex})",opts,(root/"main.tex").string());
    check(!r&&!r.diagnostics.empty(),"structured diagnostic");
    const auto& diagnostic=r.diagnostics.front();
    check(diagnostic.primary&&diagnostic.primary->file==(root/"child.tex").string()&&diagnostic.primary->begin==0&&diagnostic.primary->end==6,"included original diagnostic span");
    check(!diagnostic.fixes.empty(),"guarded typo fixes");
    auto fix=diagnostic.fixes.front();
    auto preview=d::preview_fix(r.sources,fix);
    check(bool(preview)&&preview.sources->file((root/"child.tex").string()).text().find("\\hello")==0,"preview correct guarded fix");
    r.sources.replace((root/"child.tex").string(),"modified");
    check(!d::preview_fix(r.sources,fix),"stale edits rejected");
    check(!diagnostic.provenance.empty(),"include provenance");

    fs::create_directory(root/"figures");
    const auto svg=R"SVG(<svg xmlns="http://www.w3.org/2000/svg" width="32" height="16">
<path d="M2 2H30V14H2Z" fill="#ff0000" stroke="#0000ff"/>
</svg>)SVG";
    write(root/"figures"/"figure.tex",R"(\includesvg{red_box.svg})");
    write(root/"figures"/"red_box.svg",svg);
    write(outside/"secret.svg",svg);
    fs::create_symlink(outside/"secret.svg",root/"link.svg");
    opts.format=Format::xhtml;
    r=c.compile(R"(\input{figures/figure.tex})",opts,(root/"main.tex").string());
    check(bool(r),r.error.c_str());
    const auto drawing=drawing_from_node(r.document.root.children.at(0).children.at(0));
    check(std::abs(drawing.width-24)<1e-4&&std::abs(drawing.height-12)<1e-4,"SVG pixel conversion");
    const auto& stroke=std::get<quoinstone::graphics::Paint>(drawing.operations.at(0)).stroke;
    check(stroke&&stroke->miter_limit==4,"SVG miter limit survives the drawing record");
    check(r.bytes.find("fill=\"rgb(100.000000%,0.000000%,0.000000%)\"")!=std::string::npos&&
          r.bytes.find("stroke=\"rgb(0.000000%,0.000000%,100.000000%)\"")!=std::string::npos,"SVG fill and stroke survive import");
    check(r.include_edges.size()==2&&r.include_edges.back()==
          std::pair{(root/"figures"/"figure.tex").string(),(root/"figures"/"red_box.svg").string()},
          "SVG resolves relative to included source and records dependency");
    for(auto format:{Format::pdf,Format::postscript}){
        opts.format=format;
        r=c.compile(R"(\includesvg{figures/red_box.svg})",opts,(root/"main.tex").string());
        check(bool(r),r.error.c_str());
        const auto paint=format==Format::pdf?"1.000000 0.000000 0.000000 rg":"1.000000 0.000000 0.000000 setrgbcolor";
        check(r.bytes.find(paint)!=std::string::npos,"SVG vector paint in paginated output");
    }
    r=c.compile(R"(\includesvg{link.svg})",opts,(root/"main.tex").string());
    check(!r&&r.error.find("outside allowed roots")!=std::string::npos,"SVG symlink escape");
    opts.resource_policy.max_resource_bytes=10;
    r=c.compile(R"(\includesvg{figures/red_box.svg})",opts,(root/"main.tex").string());
    check(!r&&r.error.find("resource size/type limit")!=std::string::npos,"SVG resource budget");
    std::cout<<"resource and diagnostic tests passed\n";
}
