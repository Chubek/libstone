#pragma once
#include <postscript/math.hpp>
#include <algorithm>
#include <cmath>
#include <charconv>
#include <stdexcept>
#include <utility>
namespace quoinstone::postscript::math::detail {
inline void place(Box& b,Box child,double x,double y){
    b.metrics.width=std::max(b.metrics.width,x+child.metrics.width);
    b.metrics.ascent=std::max(b.metrics.ascent,y+child.metrics.ascent);
    b.metrics.descent=std::max(b.metrics.descent,child.metrics.descent-y);
    for(auto& m:child.text){m.x+=x;m.y+=y;b.text.push_back(std::move(m));}
    for(auto& m:child.glyphs){m.x+=x;m.y+=y;b.glyphs.push_back(std::move(m));}
    for(auto& m:child.rules){m.x+=x;m.y+=y;b.rules.push_back(m);}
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
           box.text.size()+box.rules.size()+box.glyphs.size()>262144)throw std::runtime_error("invalid or oversized math box");
    }
    Box atom(std::string_view text,double s,bool italic)const{
        if(!std::isfinite(s)||s<=0||s>1440)throw std::runtime_error("math glyph size limit");
        Box b;
        if(font.glyphs)b=font.glyphs(text,s,italic);
        else {b.metrics=measure(text,s,italic);b.text.push_back({std::string(text),0,0,s,italic});}
        check(b);return b;
    }
    Box stretch(std::string_view text,double s,double target,bool vertical)const{
        if(font.stretch){auto b=font.stretch(text,s,target,vertical);check(b);return b;}
        auto b=atom(text,s,false);
        double extent=vertical?b.metrics.ascent+b.metrics.descent:b.metrics.width;
        if(extent>0&&extent<target)b=atom(text,s*target/extent,false);
        return b;
    }
    static Style parse(std::string_view s){return s=="display"?Style::display:s=="text"?Style::text:s=="script"?Style::script:Style::scriptscript;}
public:
    Builder(const Measure& m,const FontServices& f,double root):measure(m),font(f),base(root){
        const auto& p=f.parameters;
        if(!valid(p.script_scale)||!valid(p.scriptscript_scale)||p.script_scale<=0||p.script_scale>1||p.scriptscript_scale<=0||p.scriptscript_scale>p.script_scale)
            throw std::runtime_error("invalid math font scales");
        for(double c:p.constants)if(!valid(c)||std::abs(c)>100)throw std::runtime_error("invalid math font constant");
    }
    Box make(const Node& n,MathStyle st)const {
        Box b;double s=size(st);bool disp=st.level==Style::display;
        auto at=[&](size_t i,MathStyle style){return make(n.children[i],style);};
        switch(n.kind){
        case Kind::identifier:case Kind::number:case Kind::oper:case Kind::text:
            return atom(n.text,s,n.kind==Kind::identifier);
        case Kind::large_operator:
            return disp?stretch(n.text,s,font.parameters.display_operator_min*s,true):atom(n.text,s,false);
        case Kind::style:return at(0,{parse(n.text),false});
        case Kind::atom_class:case Kind::limits:return at(0,st);
        case Kind::choice:return at(static_cast<unsigned>(st.level),st);
        case Kind::space:{double mu=0;std::from_chars(n.text.data(),n.text.data()+n.text.size(),mu);b.metrics.width=std::max(0.,mu*s/18);return b;}
        case Kind::row:{
            double x=0;
            for(size_t i=0;i<n.children.size();++i){
                const auto& c=n.children[i];if(i&&(atom_class(c)!=AtomClass::ord||atom_class(n.children[i-1])!=AtomClass::ord))x+=s*.12;
                auto a=make(c,st);double w=a.metrics.width;place(b,std::move(a),x,0);x+=w;
            }
            b.metrics.width=std::max(b.metrics.width,x);break;
        }
        case Kind::fraction:case Kind::stack:{
            auto a=at(0,fraction_style(st,false)),d=at(1,fraction_style(st,true));
            double axis=v(1,st),thick=n.kind==Kind::fraction?std::max(0.,v(34,st)):0;
            double ay=std::max(v(disp?29:28,st),axis+thick/2+std::max(0.,v(disp?33:32,st))+a.metrics.descent);
            double dy=-std::max(v(disp?31:30,st),d.metrics.ascent-axis+thick/2+std::max(0.,v(disp?36:35,st)));
            double w=std::max(a.metrics.width,d.metrics.width)+s*.3,ax=(w-a.metrics.width)/2,dx=(w-d.metrics.width)/2;
            place(b,std::move(a),ax,ay);place(b,std::move(d),dx,dy);b.metrics.width=w;
            if(thick>0){b.rules.push_back({0,axis-thick/2,w,thick});b.metrics.ascent=std::max(b.metrics.ascent,axis+thick/2);b.metrics.descent=std::max(b.metrics.descent,-axis+thick/2);}
            break;
        }
        case Kind::radical:case Kind::root:{
            auto a=at(0,{st.level,true});
            double thick=std::max(0.,v(47,st)),top=a.metrics.ascent+std::max(0.,v(disp?46:45,st));
            auto r=stretch("√",s,top+thick+a.metrics.descent,true);
            double x=0;if(n.kind==Kind::root){auto index=at(1,{Style::scriptscript,false});x=index.metrics.width;place(b,std::move(index),0,top*.6);}
            double rw=r.metrics.width,aw=a.metrics.width,ry=top+thick-r.metrics.ascent;
            place(b,std::move(r),x,ry);place(b,std::move(a),x+rw,0);b.rules.push_back({x+rw,top,aw,thick});
            b.metrics.ascent=std::max(b.metrics.ascent,top+thick);break;
        }
        case Kind::fenced:{
            auto a=at(1,st);double h=std::max(s,a.metrics.ascent+a.metrics.descent),axis=v(1,st),x=0;
            for(size_t i=0;i<3;++i){
                if(i==1){double w=a.metrics.width;place(b,std::move(a),x,0);x+=w;continue;}
                if(n.children[i].text.empty())continue;
                auto f=stretch(n.children[i].text,s,h,true);
                double w=f.metrics.width,y=axis-(f.metrics.ascent-f.metrics.descent)/2;
                place(b,std::move(f),x,y);x+=w;
            }break;
        }
        case Kind::sub:case Kind::sup:case Kind::subsup:{
            auto a=at(0,st);double asc=a.metrics.ascent,desc=a.metrics.descent,w=a.metrics.width;
            Box sub,sup;bool hs=n.kind!=Kind::sup,hp=n.kind!=Kind::sub;
            if(hs)sub=at(1,script_style(st,true));
            if(hp)sup=at(n.kind==Kind::sup?1:2,script_style(st,false));
            if(uses_limits(n.children[0],st)){
                double width=std::max({w,sub.metrics.width,sup.metrics.width});
                place(b,std::move(a),(width-w)/2,0);
                if(hs){double x=(width-sub.metrics.width)/2,y=-std::max(v(16,st),desc+sub.metrics.ascent+v(15,st));place(b,std::move(sub),x,y);}
                if(hp){double x=(width-sup.metrics.width)/2,y=std::max(v(15-1,st),asc+sup.metrics.descent+v(14-1,st));place(b,std::move(sup),x,y);}
            }else{
                place(b,std::move(a),0,0);
                double sy=hs?-std::max({v(4,st),desc+v(6,st),sub.metrics.ascent-v(5,st)}):0;
                double py=hp?std::max({v(st.cramped?8:7,st),asc-v(10,st),sup.metrics.descent+v(9,st)}):0;
                if(hs&&hp)sy-=std::max(0.,v(11,st)-(py-sup.metrics.descent-sy-sub.metrics.ascent));
                if(hs)place(b,std::move(sub),w+s*.05,sy);
                if(hp)place(b,std::move(sup),w+s*.05,py);
            }break;
        }
        case Kind::accent:{
            auto a=at(0,{st.level,true});double w=a.metrics.width,asc=a.metrics.ascent,desc=a.metrics.descent;
            place(b,std::move(a),0,0);
            if(n.text=="overline"||n.text=="underline"){
                bool under=n.text=="underline";double gap=std::max(0.,v(under?42:39,st)),th=std::max(0.,v(under?43:40,st));
                double y=under?-desc-gap-th:asc+gap;b.rules.push_back({0,y,w,th});b.metrics.ascent=std::max(b.metrics.ascent,y+th);b.metrics.descent=std::max(b.metrics.descent,-y);
            }else{
                auto text=n.text=="hat"||n.text=="widehat"?"^":n.text=="tilde"||n.text=="widetilde"?"~":n.text=="vec"?"→":n.text=="dot"?"˙":n.text=="ddot"?"¨":"¯";
                auto mark=n.text=="widehat"||n.text=="widetilde"||n.text=="vec"?stretch(text,s,w,false):atom(text,s,false);
                double x=(w-mark.metrics.width)/2,y=asc+mark.metrics.descent+s*.05;place(b,std::move(mark),std::max(0.,x),y);
            }break;
        }
        case Kind::table:{
            size_t cols=n.text.size();std::vector<double> widths(cols),as,ds;std::vector<std::vector<Box>> cells;
            for(auto& row:n.children){std::vector<Box> line;double a=0,d=0;for(size_t j=0;j<cols;++j){auto c=make(row.children[j],{Style::text,false});widths[j]=std::max(widths[j],c.metrics.width);a=std::max(a,c.metrics.ascent);d=std::max(d,c.metrics.descent);line.push_back(std::move(c));}as.push_back(a);ds.push_back(d);cells.push_back(std::move(line));}
            double total=0;for(size_t j=0;j<as.size();++j)total+=as[j]+ds[j]+(j?s*.3:0);
            double top=v(1,st)+total/2;
            for(size_t i=0;i<cells.size();++i){double y=top-as[i],x=0;for(size_t j=0;j<cols;++j){auto& c=cells[i][j];double off=n.text[j]=='l'?0:n.text[j]=='r'?widths[j]-c.metrics.width:(widths[j]-c.metrics.width)/2;place(b,std::move(c),x+off,y);x+=widths[j]+s*.8;}top=y-ds[i]-s*.3;}
            break;
        }
        case Kind::table_row:throw std::runtime_error("orphan math table row");
        }
        check(b);return b;
    }
};
}
