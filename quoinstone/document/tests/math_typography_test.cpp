#include <quoinstone/latex.hpp>
#include <quoinstone/math.hpp>
#include "../math_font_provider.hpp"
#include "../typography.hpp"
#include <postscript/math.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace d=quoinstone::document;
namespace m=quoinstone::postscript::math;

static void check(bool yes,const char* why){if(!yes)throw std::runtime_error(why);}
static bool near(double a,double b){return std::abs(a-b)<1e-5;}
template<class F>static void reject(F f){bool failed=false;try{f();}catch(const std::exception&){failed=true;}check(failed,"expected rejection");}

int main(int argc,char** argv){
    try{
        check(argc==2,"math font path");
        auto hb=d::typography::open_font(argv[1],1000);
        check(bool(hb),"open font");d::detail::MathFont face(hb.get());auto service=face.services();
        // Compare parsed design-unit data with the independent HarfBuzz MATH reader.
        auto& p=service.parameters;
        check(near(p.constants[1],hb_ot_math_get_constant(hb.get(),HB_OT_MATH_CONSTANT_AXIS_HEIGHT)/1000.),"MATH axis");
        check(near(p.constants[34],hb_ot_math_get_constant(hb.get(),HB_OT_MATH_CONSTANT_FRACTION_RULE_THICKNESS)/1000.),"MATH rule");
        check(near(p.script_scale,hb_ot_math_get_constant(hb.get(),HB_OT_MATH_CONSTANT_SCRIPT_PERCENT_SCALE_DOWN)/100.),"MATH script scale");
        auto tall=service.stretch("(",10,120,true);
        check(tall.glyphs.size()>1,"actual vertical assembly");
        check(tall.ink_top-tall.ink_bottom>=118,"vertical ink coverage");
        for(auto& g:tall.glyphs)check(near(g.size,10),"assembly not glyph scaling");
        auto wide=service.stretch("⃗",10,95,false);
        check(wide.glyphs.size()>1&&wide.metrics.width>=95-1e-5,"actual horizontal assembly");
        for(auto& g:wide.glyphs)check(near(g.size,10),"horizontal assembly not scaling");
        auto hat=service.stretch("̂",10,70,false);
        check(hat.glyphs.size()==1&&hat.glyphs[0].scale_x>1&&hat.glyphs[0].scale_y==1&&hat.metrics.width>=70-1e-5,"horizontal accent fallback only scales width");
        check(hat.metrics.ascent+hat.metrics.descent<15,"widehat height remains normal");
        auto glyph=service.glyphs("x",12,true);hb_codepoint_t italic=0;
        check(hb_font_get_nominal_glyph(hb.get(),0x1D465,&italic)&&glyph.glyphs.size()==1&&glyph.glyphs[0].id==italic,"math italic glyph selection");
        check(glyph.glyphs[0].logical=="x","original logical Unicode");
        auto measure=[](std::string_view,double size,bool){return m::Metrics{size*.5,size*.7,size*.2};};
        const m::Node x{m::Kind::identifier,"x",{}},plus{m::Kind::oper,"+",{}},eq{m::Kind::oper,"=",{}};
        const m::Node two{m::Kind::number,"2",{}};
        const m::Node nested_scripts{m::Kind::sup,"",{two,{m::Kind::sup,"",{two,two}}}};
        auto styled_only=service;
        styled_only.glyphs={};
        auto scripts=m::typeset(m::Formula{nested_scripts,false},12,{},styled_only);
        hb_codepoint_t normal_two=0,script_two=0,scriptscript_two=0;
        check(hb_font_get_nominal_glyph(hb.get(),'2',&normal_two)&&
              hb_font_get_glyph_from_name(hb.get(),"two.ssty1",-1,&script_two)&&
              hb_font_get_glyph_from_name(hb.get(),"two.ssty2",-1,&scriptscript_two),"bundled script alternates");
        check(scripts.glyphs.size()==3&&scripts.glyphs[0].id==normal_two&&
              scripts.glyphs[1].id==script_two&&scripts.glyphs[2].id==scriptscript_two,"OpenType script glyph selection");
        check(near(scripts.glyphs[1].size,12*p.script_scale)&&near(scripts.glyphs[2].size,12*p.scriptscript_scale)&&
              scripts.glyphs[2].logical=="2","script alternates preserve scale and logical text");
        auto row=[](std::initializer_list<m::Node> kids){return m::Node{m::Kind::row,"",kids};};
        check(near(m::typeset(row({plus,x}),18,measure).metrics.width,18),"unary binary noad becomes ordinary");
        check(near(m::typeset(row({x,plus,x}),18,measure).metrics.width,35),"binary atom medium spacing");
        check(near(m::typeset(row({x,eq,x}),18,measure).metrics.width,37),"relation thick spacing");
        check(near(m::typeset(row({x,{m::Kind::space,"-3",{}},x}),18,measure).metrics.width,15),"negative mu kern");
        m::Formula df{{m::Kind::fraction,"",{x,x}},true},tf{df.root,false};
        auto db=m::typeset(df,12,{},service),tb=m::typeset(tf,12,{},service);
        check(db.glyphs[0].size==12&&near(tb.glyphs[0].size,12*p.script_scale),"display and inline fraction styles");
        check(near(db.rules[0].height,12*p.constants[34]),"actual OpenType rule thickness");
        auto stack=m::typeset(m::Formula{{m::Kind::stack,"",{x,x}},true},12,{},service);
        check(stack.rules.empty()&&stack.metrics.ascent>0&&stack.metrics.descent>0,"stack layout");
        m::Node n{m::Kind::subsup,"",{{m::Kind::limits,"limits",{{m::Kind::large_operator,"∑",{}}}},x,x}};
        auto limits=m::typeset(m::Formula{n,true},12,{},service);
        check(limits.glyphs.size()>=3&&limits.glyphs.back().y>limits.glyphs[limits.glyphs.size()-2].y,"operator limit placement");
        auto eng=quoinstone::latex::make_engine();
        d::Options opt;opt.math_font=argv[1];opt.format=d::Format::mathml;
        auto good=eng.compile(R"(\usepackage{amsmath}\begin{align}x&=\dfrac{1}{2}\label{a}\\ y&=\sqrt[\alpha+1]{z}\notag\\z&=\mathbb{R}\label{b}\end{align} See \eqref{a} and \eqref{b}.)",opt);
        check(bool(good),good.error.c_str());
        check(good.bytes.find("columnalign=\"right left right\"")!=good.bytes.npos&&good.bytes.find("ℝ")!=good.bytes.npos,"alignment and alphabets");
        auto fs=d::math_formulas(good.document.root);auto wire=m::encode_comments(fs);
        check(m::mathml_document(m::decode_comments(wire))==good.bytes,"MathML/QuoinMath/2 parity");
        auto annotated=eng.compile(R"($a\overset{2}{=}b\underset{3}{=}c\stackrel{4}{\rightarrow}d$)",opt);
        check(bool(annotated),annotated.error.c_str());
        check(annotated.bytes.find("<mover accent=\"false\">")!=annotated.bytes.npos&&
              annotated.bytes.find("<munder accentunder=\"false\">")!=annotated.bytes.npos,"vertical annotations in MathML");
        auto annotations=d::math_formulas(annotated.document.root);
        check(m::mathml_document(m::decode_comments(m::encode_comments(annotations)))==annotated.bytes,"annotation record parity");
        auto annotated_box=m::typeset(annotations.at(0),12,{},service);
        auto height=[&](std::string_view text){
            for(const auto& mark:annotated_box.glyphs)if(mark.logical==text)return mark.y;
            throw std::runtime_error("missing annotation: "+std::string(text));
        };
        check(height("2")>0&&height("3")<0&&height("4")>0,"native annotation placement");
        auto display=d::layout(good.document,opt);
        bool has_math=false;
        for(auto& page:display.pages)for(auto& line:page.lines)if(line.has_math){has_math=true;for(auto& run:line.runs)check(run.font_path==argv[1],"all math marks use selected face");}
        check(has_math,"native DisplayIR math");
        auto invalid=opt;invalid.math_font="/nonexistent/math.ttf";invalid.format=d::Format::pdf;
        check(!eng.compile("$x$",invalid),"missing explicit math font rejection");
        reject([&]{m::validate({m::Kind::table,"cc",{{m::Kind::table_row,"",{x}}}});});
        reject([&]{m::validate({m::Kind::numbered,"",{x}});});
        reject([&]{m::validate({m::Kind::style_switch,"display",{}});});
        reject([&]{m::validate({m::Kind::rule_fraction,"-1",{x,x}});});
        for(auto source:{R"($\mkern 2pt x$)",R"($\mathchoice{a}{b}{c}$)",R"($x\limits_1$)",R"(\begin{align*}x&=1\label{bad}\end{align*})",R"($\begin{array}{c}x&y\end{array}$)"})
            check(!eng.compile(source,opt),"invalid math source rejected");
        std::cout<<"math typography test passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
