#include <press/Press.hpp>
#include <iostream>
using namespace press;
#define CHECK(x) do { if(!(x))throw std::runtime_error("check failed: " #x); }while(false)
int main(){
    Context c;
    c.math_glyph=[](std::string_view s,Style style){
        auto w=style==Style::Script||style==Style::ScriptScript?Q(3):Q(6);
        return glyph(std::string(s),std::string(s),w,4,1,Rect{0,-1,w,4});
    };
    c.math_metrics=[](Style){return MathMetrics{};};
    c.delimiter=[](std::string_view s,Style,Dim h){return glyph(std::string(s),std::string(s),2,h/Q(2),h/Q(2),Rect{0,-h/Q(2),2,h/Q(2)});};
    c.shape=[](std::string_view s,const Context& ctx){return glyph(ctx.font,std::string(s),Q(static_cast<std::int64_t>(s.size()))*Q(3),4,1,{});};
    c.font="fixture";
    CHECK(shape_text(c,"abc").width==Q(9));
    auto x=Math::atom("x");auto y=Math::atom("y");
    auto f=Math::fraction(x,y);auto b=math_layout(f,Style::Text,c);
    CHECK(b.width==Q(7)&&b.marks.size()==3);
    auto num=b.marks[0],bar=b.marks[1],den=b.marks[2];
    CHECK(num.at.y+num.ink->y0>=bar.at.y+bar.ink->y1+Q(2));
    CHECK(den.at.y+den.ink->y1<=bar.at.y+bar.ink->y0-Q(2));
    auto script=Math::scripts(x,y,x);auto sb=math_layout(script,Style::Text,c);
    CHECK(sb.marks.size()==3&&sb.marks[2].at.y-sb.marks[1].at.y>=Q(7));
    Math root{MathKind::Root,MathClass::Ord,"√",{}, {f,x}};
    CHECK(math_layout(root,Style::Text,c).marks.size()==6);
    Math del{MathKind::Delimited,MathClass::Inner,"(",")",{f}};
    CHECK(math_layout(del,Style::Text,c).marks.size()==5);
    Math matrix{MathKind::Matrix,MathClass::Inner,{},{},{x,y,y,x},2};
    CHECK(math_layout(matrix,Style::Text,c).marks.size()==4);
    Math acc{MathKind::Accent,MathClass::Ord,"^",{},{x}};
    CHECK(math_layout(acc,Style::Text,c).marks[1].at.y>Q(4));
    auto under=script;under.kind=MathKind::UnderOver;
    CHECK(math_layout(under,Style::Text,c).marks[1].at.y<Q(-4));
    auto row=Math::row({x,Math::atom("+",MathClass::Bin),y});
    CHECK(math_layout(row,Style::Text,c).width==Q(26));
    CHECK(math_layout(row,Style::Script,c).width==Q(9));
    auto broken=matrix;broken.columns=3;
    bool invalid=false;try{(void)math_layout(broken,Style::Text,c);}catch(const Error&){invalid=true;}CHECK(invalid);
    std::cout<<"math: fraction, scripts, roots, delimiters, matrix, accents, under/over, classes and shaping provider passed\n";
}
