#include "../token_machine.hpp"
#include "../format_io.hpp"
#include <quoinstone/document.hpp>
#include <iostream>
#include <stdexcept>
#include <cmath>
using namespace quoinstone::document;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::string("layout regression line ")+std::to_string(__LINE__)+": " #x); } while(false)
static std::string tokens(TokenMachine& machine){std::string result;for(const auto&t:machine.run())if(t.cat!=Cat::space&&t.cat!=Cat::begin&&t.cat!=Cat::end)result+=t.text;return result;}
static DisplayIR laid(std::string_view text, Options options={}) { Compiler compiler; return layout(compiler.parse(text),options); }
static double gx(const DisplayIR& d,std::string_view logical) {for(auto& page:d.pages)for(auto& line:page.lines)for(auto& run:line.runs)for(auto& g:run.glyphs)if(g.logical==logical)return g.x;throw std::runtime_error("glyph not found");}
static double gy(const DisplayIR& d,std::string_view logical) {for(auto& page:d.pages)for(auto& line:page.lines)for(auto& run:line.runs)for(auto& g:run.glyphs)if(g.logical==logical)return g.y;throw std::runtime_error("glyph not found");}
static bool near(double a,double b) { return std::abs(a-b)<0.0001; }
static void drawing_layout() {
    namespace g=quoinstone::graphics;
    Options o;
    o.justify=false;
    Compiler compiler;
    const auto doc=compiler.parse(R"(\dimen2=24bp
\def\mark{\qdraw{\dimen2}{22bp}{8bp}{save; transform 1 0 0 1 1 0;
  move 0 0; cubic 4 22 17 22 21 0; stroke 1 0 0.4 1;
  rect 0 -7 21 6; fill 0.5 0 0; text 2 0 8 0 0 0 {A\%}; restore}}
A\mark B)");
    const auto display=layout(doc,o);
    CHECK(display.pages.size()==1);
    const auto& line=display.pages.at(0).lines.at(0);
    CHECK(line.drawings.size()==1 && line.logical_text=="AB");
    const auto& placed=line.drawings.front();
    CHECK(near(placed.drawing.width,24));
    CHECK(near(placed.drawing.height,22));
    CHECK(near(placed.drawing.depth,8));
    CHECK(near(placed.y,gy(display,"A")) && near(placed.y,gy(display,"B")));
    CHECK(near(placed.y+placed.drawing.height,o.page_height-o.margin));
    CHECK(near(gx(display,"B"),placed.x+placed.drawing.width));
    CHECK(placed.drawing.operations.size()==6);
    CHECK(std::get<g::Text>(placed.drawing.operations.at(4)).text=="A%");

    const auto aligned=laid(R"(\hfil\qdraw{15bp}{10bp}{2bp}{})",o);
    const auto& flush_right=aligned.pages.at(0).lines.at(0).drawings.at(0);
    CHECK(near(flush_right.x+flush_right.drawing.width,o.page_width-o.margin));
    compiler.register_environment("center","center");
    const auto centered=layout(compiler.parse(R"(\begin{center}\qdraw{20bp}{5bp}{0pt}{}\end{center})"),o);
    CHECK(near(centered.pages.at(0).lines.at(0).drawings.at(0).x,(o.page_width-20)/2));
    const auto rtl=laid(R"(א\qdraw{20bp}{5bp}{0pt}{}ב)",o);
    const auto& between=rtl.pages.at(0).lines.at(0).drawings.at(0);
    CHECK(gx(rtl,"ב")<between.x && near(between.x+between.drawing.width,gx(rtl,"א")));

    o.page_width=100;
    o.margin=20;
    const auto wrapped=laid(R"(A \qdraw{58bp}{10bp}{2bp}{} B)",o);
    CHECK(wrapped.pages.at(0).lines.size()==3);
    CHECK(wrapped.pages.at(0).lines.at(1).drawings.size()==1);
    CHECK(wrapped.pages.at(0).lines.at(1).logical_text.empty());
    try {
        (void)laid(R"(\hbox{A \qdraw{58bp}{10bp}{2bp}{}})",o);
        throw std::runtime_error("oversized drawing box accepted");
    } catch (const std::runtime_error& e) {
        CHECK(std::string_view(e.what()).find("no feasible line layout")!=std::string_view::npos);
    }

    o.page_height=100;
    const auto paged=laid(R"(A\qdraw{15bp}{10bp}{45bp}{} \\ B)",o);
    CHECK(paged.pages.size()==2);
    const auto& on_first_page=paged.pages.at(0).lines.at(0).drawings.at(0);
    CHECK(on_first_page.y-on_first_page.drawing.depth>=o.margin);
    CHECK(paged.pages.at(1).lines.at(0).logical_text=="B");
    try {
        (void)laid(R"(\qdraw{15bp}{10bp}{60bp}{})",o);
        throw std::runtime_error("oversized drawing height accepted");
    } catch (const std::runtime_error& e) {
        CHECK(std::string_view(e.what()).find("exceeds page height")!=std::string_view::npos);
    }

    o.format=Format::docir;
    const auto valid=compiler.compile(R"(\qdraw{1pt}{1pt}{0pt}{})",o);
    CHECK(valid && valid.bytes.find("drawing")!=std::string::npos);
    for (const auto& source : {R"(\qdraw{-1pt}{1pt}{0pt}{})",
                                R"(\qdraw{1pt extra}{1pt}{0pt}{})",
                                R"(\qdraw{1pt}{1pt}{0pt}{restore})",
                                R"(\qdraw{1pt}{1pt}{0pt}{rect 0 0 1 1; fill 2 0 0})",
                                R"(\qdraw{1pt}{1pt}{0pt}{\errmessage{executed}})"}) {
        const auto invalid=compiler.compile(source,o);
        CHECK(!invalid && invalid.error.find("drawing")!=std::string::npos);
    }
}
int main(){try{
    CHECK(texlayout::dimension("1","pt")==65536);
    CHECK(texlayout::dimension("1","in")==4736287);
    CHECK(texlayout::dimension("0.5","sp")==1);
    CHECK(texlayout::dimension("-0.5","sp")==-1);
    CHECK(texlayout::dimension("1000.000000000","pt")==1000*texlayout::unity);
    CHECK(texlayout::dimension("1073741823.000000000","sp")==texlayout::max_dimen);
    CHECK(texlayout::dimension(texlayout::pt_string(texlayout::max_dimen).substr(0,texlayout::pt_string(texlayout::max_dimen).size()-2),"pt")==texlayout::max_dimen);
    try { (void)texlayout::dimension("1073741824.000000000","sp"); throw std::runtime_error("oversized dimension accepted"); }
    catch(const std::overflow_error&) {}
    TokenMachine scoped(R"(\dimen0=1pt {\dimen0=2pt \the\dimen0}\the\dimen0)");CHECK(tokens(scoped)=="2pt1pt");
    TokenMachine arithmetic(R"(\dimen0=1pt \advance\dimen0 by 0.5pt \multiply\dimen0 by 2 \ifdim\dimen0=3pt yes\else no\fi)");CHECK(tokens(arithmetic)=="yes");
    TokenMachine box(R"(\def\word{old}\setbox2=\hbox{\word}\def\word{new}\copy2\box2\copy2)");CHECK(tokens(box)=="hboxoldhboxold");
    TokenMachine capture(R"(\count1=7 \setbox1=\hbox{\count1=3 \the\count1}\the\count1\box1)");CHECK(tokens(capture)=="7hbox3");
    TokenMachine persistent(R"(\dimen3=2pt \skip1=1pt plus 2fil minus 1pt \setbox0=\hbox{stored})");CHECK(tokens(persistent).empty());
    format_io::Writer writer;writer.raw(format_io::magic);persistent.dump(writer);
    TokenMachine loaded(R"(\the\dimen3 \the\skip1 \box0\copy0)");format_io::Reader reader(writer.bytes);loaded.load(reader);CHECK(reader.done());CHECK(tokens(loaded)=="2pt1ptplus2filminus1pthboxstored");
    Options o;o.justify=false;auto baseline=laid("AB",o);auto spaced=laid(R"(A\hskip10pt B)",o);
    CHECK(gx(spaced,"B")-gx(baseline,"B")>9.9);
    auto forced=laid(R"(A\penalty-10000 B)",o);CHECK(gy(forced,"A")>gy(forced,"B"));
    auto vertical=laid(R"(A\par\vskip20pt B)",o);CHECK(gy(vertical,"A")-gy(vertical,"B")>20);
    auto foot=laid(R"(A\insert0{Bottom note.}B)",o);CHECK(foot.pages.size()==1);
    bool bottom=false,reference=false;for(auto& line:foot.pages[0].lines){if(line.semantic_role=="Note"){bottom=true;CHECK(line.logical_text.find("Bottom")!=std::string::npos);CHECK(!line.runs.empty()&&line.runs.front().glyphs.front().y<o.margin+30);}else if(line.logical_text.find("[1]")!=std::string::npos)reference=true;}
    CHECK(bottom&&reference);
    auto page=laid(R"(A\par\vfill B)",o);CHECK(gy(page,"A")-gy(page,"B")>400);
    auto boxed=laid(R"(\setbox0=\hbox{AB}\copy0\box0)",o);CHECK(!boxed.pages.empty());
     auto explicit_pages=laid(R"(A\newpage B)",o);CHECK(explicit_pages.pages.size()==2);
     Options small=o;small.page_width=100;small.margin=20;try{(void)laid(R"(\hbox{a very long natural box with many words})",small);throw std::runtime_error("oversized hbox accepted");}catch(const std::runtime_error&e){CHECK(std::string(e.what()).find("no feasible line layout")!=std::string::npos);}
     drawing_layout();
    std::cout<<"TeX layout tests passed\n";
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
