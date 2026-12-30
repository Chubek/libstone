#pragma once
#include "Sequence.hpp"
#include <functional>

namespace press {
enum class Style{Display,Text,Script,ScriptScript};
inline Style smaller(Style s){return s==Style::Display||s==Style::Text?Style::Script:Style::ScriptScript;}
enum class MathClass{Ord,Op,Bin,Rel,Open,Close,Punct,Inner};
enum class MathKind{Atom,Row,Fraction,Root,Script,UnderOver,Delimited,Matrix,Accent};
struct Math{
    MathKind kind=MathKind::Atom;
    MathClass cls=MathClass::Ord;
    std::string symbol,closing;
    std::vector<Math> children;
    std::size_t columns=0; // Matrix is row-major
    bool sub=false,sup=false; // scripts: base, optional lower, optional upper
    static Math atom(std::string s,MathClass c=MathClass::Ord){return {MathKind::Atom,c,std::move(s),{}, {},0,false,false};}
    static Math row(std::vector<Math> c){return {MathKind::Row,MathClass::Inner,{},{},std::move(c),0,false,false};}
    static Math fraction(Math a,Math b){return {MathKind::Fraction,MathClass::Inner,{},{},{std::move(a),std::move(b)},0,false,false};}
    static Math scripts(Math base,std::optional<Math> lo,std::optional<Math> hi){
        Math r{MathKind::Script,base.cls,{},{},{std::move(base)},0,bool(lo),bool(hi)};
        if(lo)r.children.push_back(std::move(*lo));
        if(hi)r.children.push_back(std::move(*hi));
        return r;
    }
};
struct MathMetrics{
    Dim axis{2},rule_width{1},fraction_gap{2},script_gap{2},script_raise{4},script_drop{3};
    Dim radical_gap{1},delimiter_padding{1},matrix_column_gap{3},matrix_row_gap{2},accent_gap{1};
    Dim mu{1};
    void validate()const{
        for(auto q:{rule_width,fraction_gap,script_gap,script_raise,script_drop,radical_gap,
                    delimiter_padding,matrix_column_gap,matrix_row_gap,accent_gap,mu})require(q>=Q(0),"negative math metric");
    }
};
struct Context{
    std::string font,language;
    enum class Writing{LTR,RTL,Vertical} writing=Writing::LTR;
    std::function<Box(std::string_view,const Context&)> shape;
    std::function<Box(std::string_view,Style)> math_glyph;
    std::function<Box(std::string_view,Style,Dim)> delimiter;
    std::function<MathMetrics(Style)> math_metrics;
};
inline Box shape_text(const Context& c,std::string_view s,Limits l={}){
    bounded(s.size()<=l.bytes,"text size limit");require(bool(c.shape),"no shaping provider");
    auto b=c.shape(s,c);b.validate(l);return b;
}
namespace detail {
inline Box math_combine(std::vector<std::pair<Box,Point>> placed,Limits l){
    Box b;
    for(auto& x:placed){
        b.width=max(b.width,x.second.x+x.first.width);
        b.height=max(b.height,x.second.y+x.first.height);
        b.depth=max(b.depth,x.first.depth-x.second.y);
        place(b,x.first,x.second,l);
    }b.validate(l);return b;
}
inline MathClass spacing_class(const std::vector<Math>& x,std::size_t i){
    auto c=x[i].cls;
    if(c!=MathClass::Bin)return c;
    if(i==0||i+1==x.size())return MathClass::Ord;
    auto prev=x[i-1].cls,next=x[i+1].cls;
    if(prev==MathClass::Bin||prev==MathClass::Op||prev==MathClass::Rel||prev==MathClass::Open||prev==MathClass::Punct||
       next==MathClass::Rel||next==MathClass::Close||next==MathClass::Punct)return MathClass::Ord;
    return c;
}
inline Q math_space(MathClass a,MathClass b,const MathMetrics& m,Style s){
    if(s==Style::Script||s==Style::ScriptScript)return 0;
    if(a==MathClass::Open||b==MathClass::Close||b==MathClass::Punct)return 0;
    if(a==MathClass::Rel||b==MathClass::Rel)return m.mu*Q(5);
    if(a==MathClass::Bin||b==MathClass::Bin)return m.mu*Q(4);
    if(a==MathClass::Op||b==MathClass::Op||a==MathClass::Punct||a==MathClass::Inner||b==MathClass::Inner)return m.mu*Q(3);
    return 0;
}
inline Box math_impl(const Math& t,Style s,const Context& ctx,Limits l,std::size_t level,std::size_t& work){
    bounded(level<=l.depth&&work>0&&t.children.size()<=l.items,"math expression limit");--work;
    bounded(t.symbol.size()<=l.bytes&&t.closing.size()<=l.bytes,"math symbol limit");
    require(bool(ctx.math_metrics)&&bool(ctx.math_glyph),"no math provider");
    auto m=ctx.math_metrics(s);m.validate();
    auto child=[&](std::size_t i,Style style){return math_impl(t.children.at(i),style,ctx,l,level+1,work);};
    auto glyph=[&](const std::string& n){auto b=ctx.math_glyph(n,s);b.validate(l);require(b.width>=Q(0),"negative math glyph advance");return b;};
    auto tall=[&](const std::string& n,Dim h){
        require(bool(ctx.delimiter),"no stretchy delimiter provider");auto b=ctx.delimiter(n,s,h);
        b.validate(l);require(b.width>=Q(0)&&b.height+b.depth>=h,"undersized delimiter");return b;
    };
    using K=MathKind;std::vector<std::pair<Box,Point>> out;
    switch(t.kind){
    case K::Atom:require(t.children.empty(),"atom arity");return glyph(t.symbol);
    case K::Row:{
        Q x;
        for(std::size_t i=0;i<t.children.size();++i){
            if(i)x+=math_space(spacing_class(t.children,i-1),spacing_class(t.children,i),m,s);
            auto b=child(i,s);auto w=b.width;out.push_back({std::move(b),{x,0}});x+=w;
        }break;
    }
    case K::Fraction:{
        require(t.children.size()==2,"fraction arity");
        auto a=child(0,s==Style::Display?Style::Text:smaller(s)),b=child(1,s==Style::Display?Style::Text:smaller(s));
        auto w=max(a.width,b.width)+Q(2)*m.fraction_gap;
        auto y=m.axis+m.rule_width/Q(2)+m.fraction_gap+a.depth;
        auto z=m.axis-m.rule_width/Q(2)-m.fraction_gap-b.height;
        out={{a,{(w-a.width)/Q(2),y}},{rule(w,m.rule_width/Q(2),m.rule_width/Q(2)),{0,m.axis}},
             {b,{(w-b.width)/Q(2),z}}};break;
    }
    case K::Root:{
        require(t.children.size()==1||t.children.size()==2,"root arity (radicand, optional index)");
        auto b=child(0,s);auto sign=tall(t.symbol.empty()?"√":t.symbol,b.height+b.depth+m.radical_gap+m.rule_width);
        Q offset;
        if(t.children.size()==2){auto idx=child(1,Style::ScriptScript);offset=idx.width;out.push_back({idx,{0,b.height}});}
        auto sx=offset+sign.width;
        out.push_back({sign,{offset,b.height+m.radical_gap+m.rule_width-sign.height}});
        out.push_back({rule(b.width,m.rule_width,0),{sx,b.height+m.radical_gap}});
        out.push_back({b,{sx,0}});break;
    }
    case K::Script:case K::UnderOver:{
        require(t.children.size()==1+std::size_t(t.sub)+std::size_t(t.sup),"script arity");
        auto b=child(0,s);std::optional<Box> lo,hi;
        if(t.sub)lo=child(1,smaller(s));
        if(t.sup)hi=child(t.sub?2:1,smaller(s));
        if(t.kind==K::Script){
            Q up=max(m.script_raise,hi?hi->depth+m.script_gap:Q(0));
            Q down=max(m.script_drop,lo?lo->height+m.script_gap:Q(0));
            if(lo&&hi){auto gap=up-hi->depth+down-lo->height;if(gap<m.script_gap)up+=m.script_gap-gap;}
            out.push_back({b,{}});
            if(lo)out.push_back({*lo,{b.width,-down}});
            if(hi)out.push_back({*hi,{b.width,up}});
        }else{
            auto w=max(b.width,max(lo?lo->width:Q(0),hi?hi->width:Q(0)));
            out.push_back({b,{(w-b.width)/Q(2),0}});
            if(lo)out.push_back({*lo,{(w-lo->width)/Q(2),-b.depth-m.script_gap-lo->height}});
            if(hi)out.push_back({*hi,{(w-hi->width)/Q(2),b.height+m.script_gap+hi->depth}});
        }break;
    }
    case K::Delimited:{
        require(t.children.size()==1,"delimited arity");auto b=child(0,s);
        auto h=Q(2)*max(b.height-m.axis,b.depth+m.axis)+Q(2)*m.delimiter_padding;
        Q x;
        if(!t.symbol.empty()){auto a=tall(t.symbol,h);out.push_back({a,{0,m.axis-(a.height-a.depth)/Q(2)}});x=a.width;}
        out.push_back({b,{x,0}});x+=b.width;
        if(!t.closing.empty()){auto a=tall(t.closing,h);out.push_back({a,{x,m.axis-(a.height-a.depth)/Q(2)}});}
        break;
    }
    case K::Matrix:{
        require(t.columns>0&&!t.children.empty()&&t.children.size()%t.columns==0,"matrix shape");
        auto rows=t.children.size()/t.columns;std::vector<Box> cells;
        std::vector<Q> widths(t.columns),heights(rows),depths(rows);
        for(std::size_t i=0;i<t.children.size();++i){
            auto b=child(i,s);widths[i%t.columns]=max(widths[i%t.columns],b.width);
            heights[i/t.columns]=max(heights[i/t.columns],b.height);depths[i/t.columns]=max(depths[i/t.columns],b.depth);cells.push_back(std::move(b));
        }
        Q height;for(std::size_t i=0;i<rows;++i)height+=heights[i]+depths[i]+(i?m.matrix_row_gap:Q(0));
        auto y=m.axis+height/Q(2);
        for(std::size_t i=0;i<rows;++i){
            y=y-heights[i];Q x;
            for(std::size_t j=0;j<t.columns;++j){auto& b=cells[i*t.columns+j];out.push_back({b,{x+(widths[j]-b.width)/Q(2),y}});x+=widths[j]+m.matrix_column_gap;}
            y=y-depths[i]-m.matrix_row_gap;
        }break;
    }
    case K::Accent:{
        require(t.children.size()==1,"accent arity");auto b=child(0,s),a=glyph(t.symbol);
        auto w=max(b.width,a.width);out={{b,{(w-b.width)/Q(2),0}},{a,{(w-a.width)/Q(2),b.height+m.accent_gap+a.depth}}};break;
    }
    default:throw Error("unknown math operator");
    }
    return math_combine(std::move(out),l);
}
}
inline Box math_layout(const Math& t,Style s,const Context& c,Limits l={}){
    auto work=l.work;return detail::math_impl(t,s,c,l,0,work);
}
}
