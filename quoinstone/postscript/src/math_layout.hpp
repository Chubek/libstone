#pragma once
#include <postscript/math.hpp>
#include "math_alphabet.hpp"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <stdexcept>
#include <utility>
namespace quoinstone::postscript::math::detail {
inline void place(Box& b,Box child,double x,double y){
    constexpr size_t limit=262144;
    if(b.text.size()+b.rules.size()+b.glyphs.size()+child.text.size()+child.rules.size()+child.glyphs.size()>limit)
        throw std::runtime_error("math mark budget");
    b.metrics.width=std::max(b.metrics.width,x+child.metrics.width);
    b.metrics.ascent=std::max(b.metrics.ascent,y+child.metrics.ascent);
    b.metrics.descent=std::max(b.metrics.descent,child.metrics.descent-y);
    for(auto& m:child.text){m.x+=x;m.y+=y;b.text.push_back(std::move(m));}
    for(auto& m:child.glyphs){m.x+=x;m.y+=y;b.glyphs.push_back(std::move(m));}
    for(auto& m:child.rules){m.x+=x;m.y+=y;b.rules.push_back(m);}
}
inline Style style_level(std::string_view s){return s=="display"?Style::display:s=="text"?Style::text:s=="script"?Style::script:Style::scriptscript;}
struct RowItem {size_t index;MathStyle style;double before;};
inline std::vector<RowItem> row_plan(const Node& n,MathStyle st){
    std::vector<RowItem> out;std::vector<size_t> atoms;std::vector<AtomClass> classes;
    for(size_t i=0;i<n.children.size();++i){
        const auto& c=n.children[i];
        if(c.kind==Kind::style_switch){st={style_level(c.text),false};continue;}
        out.push_back({i,st,0});
        if(c.kind!=Kind::space){atoms.push_back(out.size()-1);classes.push_back(atom_class(c));}
    }
    using C=AtomClass;
    // TeX's contextual binary-noad reclassification, ignoring explicit mu kerns.
    for(size_t i=0;i<classes.size();++i)if(classes[i]==C::bin){
        if(!i||classes[i-1]==C::bin||classes[i-1]==C::op||classes[i-1]==C::rel||classes[i-1]==C::open||classes[i-1]==C::punct||
           i+1==classes.size()||classes[i+1]==C::rel||classes[i+1]==C::close||classes[i+1]==C::punct)classes[i]=C::ord;
    }
    // 1: unconditional thin, 2: conditional medium, 3: conditional thick,
    // 4: conditional thin. Invalid bin pairs have been reclassified above.
    constexpr int spacing[8][8]={
        {0,1,2,3,0,0,0,4},{1,1,0,3,0,0,0,4},
        {2,2,0,0,2,0,0,2},{3,3,0,0,3,0,0,3},
        {0,0,0,0,0,0,0,0},{0,1,2,3,0,0,0,4},
        {4,4,0,4,4,4,4,4},{4,1,2,3,4,0,4,4}};
    for(size_t i=1;i<atoms.size();++i){
        auto& current=out[atoms[i]];
        int glue=spacing[unsigned(classes[i-1])][unsigned(classes[i])];
        if(glue==1||current.style.level<=Style::text)
            current.before=glue==1||glue==4?3:glue==2?4:glue==3?5:0;
    }
    return out;
}
class Builder {
    const Measure& measure;const FontServices& font;double base;
    double size(MathStyle st) const {
        return base*(st.level<=Style::text?1:st.level==Style::script?font.parameters.script_scale:font.parameters.scriptscript_scale);
    }
    double v(unsigned i,MathStyle st)const{return font.parameters.constants.at(i)*size(st);}
    static bool valid(double value){return std::isfinite(value)&&std::abs(value)<=1000000;}
    void check(const Box& box)const{
        auto m=box.metrics;
        if(!valid(m.width)||!valid(m.ascent)||!valid(m.descent)||m.width<0||m.ascent<0||m.descent<0||
           box.text.size()+box.rules.size()+box.glyphs.size()>262144||!valid(box.italic_correction)||!valid(box.accent_attachment)||!valid(box.ink_bottom)||!valid(box.ink_top)||box.ink_bottom>box.ink_top)throw std::runtime_error("invalid or oversized math box");
        for(const auto& g:box.glyphs)if(!g.id||!valid(g.x)||!valid(g.y)||!valid(g.size)||g.size<=0||!valid(g.advance)||!valid(g.scale_x)||!valid(g.scale_y)||g.scale_x<=0||g.scale_y<=0||g.scale_x>64||g.scale_y>64)throw std::runtime_error("invalid math glyph mark");
        for(const auto& g:box.text)if(!valid(g.x)||!valid(g.y)||!valid(g.size)||g.size<=0)throw std::runtime_error("invalid math text mark");
        for(const auto& r:box.rules)if(!valid(r.x)||!valid(r.y)||!valid(r.width)||!valid(r.height)||r.width<0||r.height<0)throw std::runtime_error("invalid math rule mark");
    }
    Box atom(std::string_view text,double s,bool italic,MathStyle st={})const{
        if(!std::isfinite(s)||s<=0||s>1440)throw std::runtime_error("math glyph size limit");
        Box b;
        if(font.styled_glyphs)b=font.styled_glyphs(text,s,italic,st);
        else if(font.glyphs)b=font.glyphs(text,s,italic);
        else {b.metrics=measure(text,s,italic);b.text.push_back({std::string(text),0,0,s,italic});}
        check(b);return b;
    }
    Box stretch(std::string_view text,double s,double target,bool vertical,MathStyle st)const{
        if(font.stretch){auto b=font.stretch(text,s,target,vertical);check(b);return b;}
        auto b=atom(text,s,false,st);
        double extent=vertical?b.metrics.ascent+b.metrics.descent:b.metrics.width;
        if(extent>0&&extent<target)b=atom(text,s*target/extent,false,st);
        return b;
    }

    Box vertical_scripts(Box nucleus,Box* lower,Box* upper,double correction,MathStyle st)const{
        Box b;
        double width=nucleus.metrics.width,ascent=nucleus.metrics.ascent,descent=nucleus.metrics.descent;
        double lx=lower?(width-lower->metrics.width)/2-correction/2:0;
        double ux=upper?(width-upper->metrics.width)/2+correction/2:0;
        double left=std::min({0.,lx,ux});
        place(b,std::move(nucleus),-left,0);
        if(lower){
            double y=-std::max(v(17,st),descent+lower->metrics.ascent+std::max(0.,v(16,st)));
            place(b,std::move(*lower),lx-left,y);
        }
        if(upper){
            double y=std::max(v(15,st),ascent+upper->metrics.descent+std::max(0.,v(14,st)));
            place(b,std::move(*upper),ux-left,y);
        }
        return b;
    }

public:
    Builder(const Measure& m,const FontServices& f,double root):measure(m),font(f),base(root){
        const auto& p=f.parameters;
        if(!valid(p.delimiter_min)||p.delimiter_min<0||!valid(p.display_operator_min)||p.display_operator_min<0||!valid(p.radical_degree_raise)||p.radical_degree_raise<0||p.radical_degree_raise>1||!valid(p.script_scale)||!valid(p.scriptscript_scale)||p.script_scale<=0||p.script_scale>1||p.scriptscript_scale<=0||p.scriptscript_scale>p.script_scale)
            throw std::runtime_error("invalid math font scales");
        for(double c:p.constants)if(!valid(c)||std::abs(c)>100)throw std::runtime_error("invalid math font constant");
    }
    Box make(const Node& n,MathStyle st,std::string_view variant={})const {
        Box b;double s=size(st);bool disp=st.level==Style::display;
        auto at=[&](size_t i,MathStyle style){return make(n.children[i],style,variant);};
        switch(n.kind){
        case Kind::identifier:case Kind::number:
            return atom(variant_text(n.text,variant),s,n.kind==Kind::identifier&&(variant.empty()||variant=="italic"),st);
        case Kind::oper:return atom(n.text,s,false,st);
        case Kind::text:if(font.inline_text){auto text=font.inline_text(n.text,s);check(text);return text;}return atom(n.text,s,false);
        case Kind::variant:return make(n.children[0],st,n.text);
        case Kind::large_operator:{
            auto op=disp?stretch(n.text,s,font.parameters.display_operator_min*s,true,st):atom(n.text,s,false,st);
            if(!disp)return op;
            auto shift=v(1,st)-(op.metrics.ascent-op.metrics.descent)/2;
            auto italic=op.italic_correction,anchor=op.accent_attachment;bool has=op.has_attachment;
            place(b,std::move(op),0,shift);b.italic_correction=italic;b.accent_attachment=anchor;b.has_attachment=has;break;
        }
        case Kind::style:return at(0,{style_level(n.text),false});
        case Kind::style_switch:throw std::runtime_error("orphan math style declaration");
        case Kind::atom_class:case Kind::limits:return at(0,st);
        case Kind::choice:return at(static_cast<unsigned>(st.level),st);
        case Kind::space:{double mu=0;std::from_chars(n.text.data(),n.text.data()+n.text.size(),mu);b.metrics.width=std::max(0.,mu*s/18);return b;}
        case Kind::row:{
            if(n.children.size()==1&&n.children[0].kind!=Kind::space&&n.children[0].kind!=Kind::style_switch)
                return make(n.children[0],st,variant);
            double x=0,min_x=0;
            for(auto item:row_plan(n,st)){
                const auto& c=n.children[item.index];double em=size(item.style);
                x+=item.before*em/18.;
                if(c.kind==Kind::space){double amount=0;std::from_chars(c.text.data(),c.text.data()+c.text.size(),amount);x+=amount*em/18.;min_x=std::min(min_x,x);continue;}
                auto a=make(c,item.style,variant);double w=a.metrics.width;place(b,std::move(a),x,0);x+=w;
            }
            if(min_x<0){for(auto& m:b.text)m.x-=min_x;for(auto& m:b.glyphs)m.x-=min_x;for(auto& m:b.rules)m.x-=min_x;b.metrics.width-=min_x;x-=min_x;}
            b.metrics.width=std::max(b.metrics.width,x);
            break;
        }
        case Kind::fraction:case Kind::stack:case Kind::rule_fraction:{
            auto a=at(0,fraction_style(st,false)),d=at(1,fraction_style(st,true));
            double axis=v(1,st),thick=n.kind==Kind::fraction?std::max(0.,v(34,st)):0;
            if(n.kind==Kind::rule_fraction)std::from_chars(n.text.data(),n.text.data()+n.text.size(),thick);
            double ay,dy;
            if(thick==0){
                ay=std::max(v(disp?19:18,st),axis+a.metrics.descent);
                dy=-std::max(v(disp?21:20,st),d.metrics.ascent-axis);
                double shortage=std::max(0.,v(disp?23:22,st)-(ay-a.metrics.descent-dy-d.metrics.ascent));
                ay+=shortage/2;dy-=shortage/2;
            }else{
                ay=std::max(v(disp?29:28,st),axis+thick/2+std::max(0.,v(disp?33:32,st))+a.metrics.descent);
                dy=-std::max(v(disp?31:30,st),d.metrics.ascent-axis+thick/2+std::max(0.,v(disp?36:35,st)));
            }
            double w=std::max(a.metrics.width,d.metrics.width)+s*.24,ax=(w-a.metrics.width)/2,dx=(w-d.metrics.width)/2;
            place(b,std::move(a),ax,ay);place(b,std::move(d),dx,dy);b.metrics.width=w;
            if(thick>0){b.rules.push_back({0,axis-thick/2,w,thick});b.metrics.ascent=std::max(b.metrics.ascent,axis+thick/2);b.metrics.descent=std::max(b.metrics.descent,-axis+thick/2);}
            break;
        }
        case Kind::radical:case Kind::root:{
            auto a=at(0,{st.level,true});
            double thick=std::max(0.,v(47,st)),top=a.metrics.ascent+std::max(0.,v(disp?46:45,st));
            auto r=stretch("√",s,top+thick+a.metrics.descent,true,st);
            double ry=top+thick-r.metrics.ascent,rw=r.metrics.width,aw=a.metrics.width,radical_x=0;
            if(n.kind==Kind::root){
                auto index=at(1,{Style::scriptscript,false});
                double before=v(49,st),after=v(50,st),degree_x=std::max(0.,before);
                radical_x=std::max(0.,degree_x+index.metrics.width+after);
                double y=ry-r.metrics.descent+(r.metrics.ascent+r.metrics.descent)*std::clamp(font.parameters.radical_degree_raise,0.,1.)+index.metrics.descent;
                place(b,std::move(index),degree_x,y);
            }
            place(b,std::move(r),radical_x,ry);place(b,std::move(a),radical_x+rw,0);
            b.rules.push_back({std::max(radical_x,radical_x+rw-thick/2),top,aw+thick/2,thick});
            b.metrics.ascent=std::max(b.metrics.ascent,top+thick+std::max(0.,v(48,st)));break;
        }
        case Kind::fenced:{
            auto a=at(1,st);double axis=v(1,st),h=std::max(s,2*std::max(a.metrics.ascent-axis,a.metrics.descent+axis)),x=0;
            for(size_t i=0;i<3;++i){
                if(i==1){double w=a.metrics.width;place(b,std::move(a),x,0);x+=w;continue;}
                if(n.children[i].text.empty())continue;
                auto f=stretch(n.children[i].text,s,h,true,st);
                double w=f.metrics.width,y=axis-(f.metrics.ascent-f.metrics.descent)/2;
                place(b,std::move(f),x,y);x+=w;
            }break;
        }
        case Kind::sub:case Kind::sup:case Kind::subsup:{
            auto a=at(0,st);double asc=a.metrics.ascent,desc=a.metrics.descent,w=a.metrics.width,ic=a.italic_correction;
            Box sub,sup;bool hs=n.kind!=Kind::sup,hp=n.kind!=Kind::sub;
            if(hs)sub=at(1,script_style(st,true));
            if(hp)sup=at(n.kind==Kind::sup?1:2,script_style(st,false));
            if(uses_limits(n.children[0],st)){
                // Italic correction is divided between the upper/lower limits.
                b=vertical_scripts(std::move(a),hs?&sub:nullptr,hp?&sup:nullptr,ic,st);
            }else{
                double sy=hs?-std::max({v(4,st),desc+v(6,st),sub.metrics.ascent-v(5,st)}):0;
                double py=hp?std::max({v(st.cramped?8:7,st),asc-v(10,st),sup.metrics.descent+v(9,st)}):0;
                if(hs&&hp){
                    double shortage=std::max(0.,v(11,st)-(py-sup.metrics.descent-sy-sub.metrics.ascent));
                    double raise=std::min(shortage,std::max(0.,v(12,st)-(py-sup.metrics.descent)));
                    py+=raise;sy-=shortage-raise;
                }
                // Compare both correction heights specified by OpenType MATH.
                auto kern_at=[&](const Box& box,KernCorner corner,double h){
                    if(!font.kern||box.glyphs.size()!=1||!box.rules.empty())return 0.;
                    const auto& g=box.glyphs.front();return font.kern(g.id,g.size,corner,h-g.y);
                };
                double sk=0,pk=0;
                if(hs){
                    auto c1=kern_at(a,KernCorner::bottom_right,sy+sub.metrics.ascent)+kern_at(sub,KernCorner::top_left,sub.metrics.ascent);
                    auto c2=kern_at(a,KernCorner::bottom_right,-desc)+kern_at(sub,KernCorner::top_left,-desc-sy);
                    sk=std::min(c1,c2);
                }
                if(hp){
                    auto c1=kern_at(a,KernCorner::top_right,py-sup.metrics.descent)+kern_at(sup,KernCorner::bottom_left,-sup.metrics.descent);
                    auto c2=kern_at(a,KernCorner::top_right,asc)+kern_at(sup,KernCorner::bottom_left,asc-py);
                    pk=std::min(c1,c2);
                }
                if(!valid(sk)||!valid(pk)||!valid(ic))throw std::runtime_error("invalid math kerning");
                place(b,std::move(a),0,0);
                if(hs)place(b,std::move(sub),std::max(0.,w+sk),sy);
                if(hp)place(b,std::move(sup),std::max(0.,w+ic+pk),py);
                b.metrics.width+=std::max(0.,v(13,st));
            }break;
        }
        case Kind::annotation:{
            auto a=at(0,st);
            bool under=n.text=="underset";
            auto note=at(1,script_style(st,under));
            b=vertical_scripts(std::move(a),under?&note:nullptr,under?nullptr:&note,0,st);
            break;
        }
        case Kind::accent:{
            auto a=at(0,{st.level,true});double w=a.metrics.width,asc=a.metrics.ascent,desc=a.metrics.descent;
            double anchor=a.has_attachment?a.accent_attachment:w/2,ic=a.italic_correction;
            if(n.text=="overline"||n.text=="underline"){
                place(b,std::move(a),0,0);
                bool under=n.text=="underline";double gap=std::max(0.,v(under?42:39,st)),th=std::max(0.,v(under?43:40,st));
                double y=under?-desc-gap-th:asc+gap;b.rules.push_back({0,y,w,th});
                b.metrics.ascent=std::max(b.metrics.ascent,y+th+(under?0:std::max(0.,v(41,st))));
                b.metrics.descent=std::max(b.metrics.descent,-y+(under?std::max(0.,v(44,st)):0));
            }else{
                auto text=n.text=="hat"||n.text=="widehat"?"̂":n.text=="tilde"||n.text=="widetilde"?"̃":n.text=="vec"?"⃗":n.text=="dot"?"̇":n.text=="ddot"?"̈":n.text=="overbrace"?"⏞":n.text=="underbrace"?"⏟":"̄";
                bool wide=n.text=="widehat"||n.text=="widetilde"||n.text=="vec"||n.text=="overbrace"||n.text=="underbrace";
                auto mark=stretch(text,s,font.stretch&&wide?w:0,false,st);
                double attach=mark.has_attachment?mark.accent_attachment:mark.metrics.width/2;
                double mark_x=anchor-attach,left=std::min(0.,mark_x);
                double bottom=mark.has_ink?mark.ink_bottom:-mark.metrics.descent;
                double y=std::max(0.,asc-v(2,st));y=std::max(y,asc-bottom+s*.015);
                if(n.text=="underbrace")y=-desc-s*.05-(mark.has_ink?mark.ink_top:mark.metrics.ascent);
                place(b,std::move(a),-left,0);place(b,std::move(mark),mark_x-left,y);
                b.accent_attachment=anchor-left;b.has_attachment=true;b.italic_correction=ic;
            }break;
        }
        case Kind::numbered:{
            auto a=at(0,st),tag=atom("("+n.text+")",s,false);double width=a.metrics.width;
            place(b,std::move(a),0,0);place(b,std::move(tag),width+s*2,0);break;
        }
        case Kind::table:{
            size_t cols=n.text.size();std::vector<double> widths(cols),as,ds;std::vector<std::vector<Box>> cells;std::vector<Box> tags;double tag_width=0;
            bool numbered=std::any_of(n.children.begin(),n.children.end(),[](auto& row){return !row.text.empty();});
            for(auto& row:n.children){
                std::vector<Box> line;double a=0,d=0;
                for(size_t j=0;j<cols;++j){
                    auto c=make(row.children[j],{st.level==Style::display?Style::text:st.level,false},variant);
                    widths[j]=std::max(widths[j],c.metrics.width);a=std::max(a,c.metrics.ascent);d=std::max(d,c.metrics.descent);line.push_back(std::move(c));
                }
                Box tag;if(!row.text.empty()){tag=atom("("+row.text+")",base,false);tag_width=std::max(tag_width,tag.metrics.width);a=std::max(a,tag.metrics.ascent);d=std::max(d,tag.metrics.descent);}tags.push_back(std::move(tag));
                as.push_back(a);ds.push_back(d);cells.push_back(std::move(line));
            }
            double total=0;for(size_t j=0;j<as.size();++j)total+=as[j]+ds[j]+(j?s*.3:0);
            double top=v(1,st)+total/2;
            for(size_t i=0;i<cells.size();++i){
                double y=top-as[i],x=0;
                for(size_t j=0;j<cols;++j){auto& c=cells[i][j];double off=n.text[j]=='l'?0:n.text[j]=='r'?widths[j]-c.metrics.width:(widths[j]-c.metrics.width)/2;place(b,std::move(c),x+off,y);x+=widths[j]+(j+1<cols?s*(n.text[j]=='r'&&n.text[j+1]=='l'?5./18.:n.text[j]=='l'&&n.text[j+1]=='r'?1.5:.8):0);}
                if(numbered){double off=tag_width-tags[i].metrics.width;place(b,std::move(tags[i]),x+s*2+off,y);}
                top=y-ds[i]-s*.3;
            }
            break;
        }
        case Kind::table_row:throw std::runtime_error("orphan math table row");
        }
        check(b);return b;
    }
};
}
