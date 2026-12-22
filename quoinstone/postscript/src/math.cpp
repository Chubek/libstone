#include <postscript/math.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace quoinstone::postscript::math {
namespace {
constexpr size_t limit=1024*1024;
void validate_impl(const Node& n,size_t depth,size_t& count){
    if(depth>128||++count>65536||n.text.size()>limit)throw std::runtime_error("math tree limit");
    size_t min=0,max=0;
    switch(n.kind){
    case Kind::row:max=65536;break;
    case Kind::fraction:case Kind::stack:case Kind::sub:case Kind::sup:case Kind::root:min=max=2;break;
    case Kind::subsup:case Kind::fenced:min=max=3;break;
    case Kind::radical:min=max=1;break;
    case Kind::identifier:case Kind::number:case Kind::oper:case Kind::text:
        if(n.text.empty())throw std::runtime_error("empty math atom");
        for(size_t i=0;i<n.text.size();){
            unsigned char c=n.text[i++];size_t k=c<128?0:c>=0xC2&&c<=0xDF?1:c>=0xE0&&c<=0xEF?2:c>=0xF0&&c<=0xF4?3:99;
            if(k>n.text.size()-i||(c<32&&c!=9&&c!=10&&c!=13))throw std::runtime_error("invalid math text");
            for(size_t j=0;j<k;++j){unsigned char b=n.text[i++];if((b&0xC0)!=0x80||(j==0&&((c==0xE0&&b<0xA0)||(c==0xED&&b>=0xA0)||(c==0xF0&&b<0x90)||(c==0xF4&&b>=0x90)))||(c==0xEF&&j==1&&static_cast<unsigned char>(n.text[i-2])==0xBF&&b>=0xBE))throw std::runtime_error("invalid math UTF-8 or XML character");}
        }break;
    default:throw std::runtime_error("unknown math node");
    }
    if(n.children.size()<min||n.children.size()>max||(!n.children.empty()&&!n.text.empty()))throw std::runtime_error("invalid math arity");
    if(n.kind==Kind::fenced){for(auto i:{0u,2u})if(n.children[i].kind!=Kind::oper&&!(n.children[i].kind==Kind::row&&n.children[i].children.empty()))throw std::runtime_error("invalid fence delimiter");}
    if(n.kind==Kind::row||min){if(!n.text.empty())throw std::runtime_error("text on math container");}
    for(auto& c:n.children)validate_impl(c,depth+1,count);
}
std::string xml(std::string_view s){std::string o;for(char c:s){switch(c){case '&':o+="&amp;";break;case '<':o+="&lt;";break;case '>':o+="&gt;";break;case '\r':o+="&#13;";break;default:o+=c;}}return o;}
std::string markup(const Node& n){
    const char* names[]={"mrow","mi","mn","mo","mtext","mfrac","mfrac","msqrt","msub","msup","msubsup","mroot","mrow"};
    if(n.kind==Kind::fenced){auto fence=[](const Node& d){return d.text.empty()?std::string{}:"<mo fence=\"true\" stretchy=\"true\">"+xml(d.text)+"</mo>";};return "<mrow>"+fence(n.children[0])+markup(n.children[1])+fence(n.children[2])+"</mrow>";}
    std::string tag=names[static_cast<unsigned>(n.kind)],s="<"+tag+(n.kind==Kind::stack?" linethickness=\"0\"":"")+">"+xml(n.text);
    for(auto& c:n.children)s+=markup(c);
    return s+"</"+tag+">";
}
void place(Box& b,Box child,double x,double y){
    b.metrics.width=std::max(b.metrics.width,x+child.metrics.width);
    b.metrics.ascent=std::max(b.metrics.ascent,y+child.metrics.ascent);
    b.metrics.descent=std::max(b.metrics.descent,child.metrics.descent-y);
    for(auto& m:child.text){m.x+=x;m.y+=y;b.text.push_back(std::move(m));}
    for(auto& m:child.rules){m.x+=x;m.y+=y;b.rules.push_back(m);}
}
Box make(const Node& n,double size,const Measure& measure){
    Box b;
    auto child=[&](size_t i,double s){return make(n.children[i],s,measure);};
    auto sized_atom=[&](std::string_view t,double points,bool italic){if(!std::isfinite(points)||points>1440||points<=0)throw std::runtime_error("math glyph size limit");Box a;a.metrics=measure(t,points,italic);if(!std::isfinite(a.metrics.width)||!std::isfinite(a.metrics.ascent)||!std::isfinite(a.metrics.descent)||a.metrics.width<0||a.metrics.ascent<0||a.metrics.descent<0)throw std::runtime_error("invalid math metrics");a.text.push_back({std::string(t),0,0,points,italic});return a;};
    auto atom=[&](std::string_view t,bool italic){return sized_atom(t,size,italic);};
    switch(n.kind){
    case Kind::identifier:case Kind::number:case Kind::oper:case Kind::text:return atom(n.text,n.kind==Kind::identifier);
    case Kind::row:{
        double x=0;for(size_t i=0;i<n.children.size();++i){auto& c=n.children[i];double gap=(i&& (c.kind==Kind::oper||n.children[i-1].kind==Kind::oper))?size*.12:0;x+=gap;auto a=make(c,size,measure);double w=a.metrics.width;place(b,std::move(a),x,0);x+=w;}break;}
    case Kind::fraction:case Kind::stack:{
        auto a=child(0,size*.80),d=child(1,size*.80);double w=std::max(a.metrics.width,d.metrics.width)+size*.30,axis=size*.23,thick=std::max(.35,size*.045);
        double ax=(w-a.metrics.width)/2,dx=(w-d.metrics.width)/2,ay=axis+size*.14+a.metrics.descent,dy=axis-size*.14-d.metrics.ascent;
        place(b,std::move(a),ax,ay);place(b,std::move(d),dx,dy);b.metrics.width=w;
        if(n.kind==Kind::fraction)b.rules.push_back({0,axis-thick/2,w,thick});
        break;}
    case Kind::radical:case Kind::root:{
        auto a=child(0,size);
        auto r=sized_atom("√",std::max(size,a.metrics.ascent+a.metrics.descent+size*.15),false);
        double top=a.metrics.ascent+size*.08,thick=std::max(.35,size*.045),shift=0;
        if(n.kind==Kind::root){auto index=child(1,size*.55);shift=std::max(0.,index.metrics.width-r.metrics.width*.35);place(b,std::move(index),0,top*.65);}
        double x=shift+r.metrics.width;
        double ry=top-r.metrics.ascent;
        place(b,std::move(r),shift,ry);place(b,std::move(a),x,0);
        b.rules.push_back({x,top,b.metrics.width-x,thick});b.metrics.ascent=std::max(b.metrics.ascent,top+thick);break;}
    case Kind::fenced:{
        auto a=child(1,size);double height=std::max(size,a.metrics.ascent+a.metrics.descent),axis=(a.metrics.ascent-a.metrics.descent)/2,x=0;
        for(size_t i=0;i<3;++i){
            if(i==1){double w=a.metrics.width;place(b,std::move(a),x,0);x+=w;continue;}
            if(n.children[i].text.empty())continue;
            auto f=sized_atom(n.children[i].text,height,false);double w=f.metrics.width,y=axis-(f.metrics.ascent-f.metrics.descent)/2;place(b,std::move(f),x,y);x+=w;
        }break;}
    case Kind::sub:case Kind::sup:case Kind::subsup:{
        auto a=child(0,size);double x=a.metrics.width+size*.05,asc=a.metrics.ascent,desc=a.metrics.descent;place(b,std::move(a),0,0);
        if(n.kind!=Kind::sup){auto sub=child(1,size*.70);double y=-std::max(size*.25,desc+sub.metrics.ascent*.55);place(b,std::move(sub),x,y);}
        if(n.kind!=Kind::sub){auto sup=child(n.kind==Kind::subsup?2:1,size*.70);double y=std::max(size*.5,asc*.72+sup.metrics.descent);place(b,std::move(sup),x,y);}break;}
    }return b;
}
void u32(std::string& o,size_t value){if(value>limit)throw std::runtime_error("math record limit");for(int i=3;i>=0;--i)o+=char(value>>(8*i));}
void pack(std::string& o,const Node& n){o+=char(n.kind);u32(o,n.text.size());o+=n.text;u32(o,n.children.size());if(o.size()>limit)throw std::runtime_error("math record limit");for(auto&c:n.children)pack(o,c);}
struct Reader{std::string_view s;size_t i=0,count=0;
    unsigned byte(){if(i==s.size())throw std::runtime_error("truncated math record");return static_cast<unsigned char>(s[i++]);}
    size_t num(){size_t n=0;for(int j=0;j<4;++j)n=(n<<8)|byte();if(n>limit)throw std::runtime_error("math record limit");return n;}
    Node node(size_t depth){if(depth>128||++count>65536)throw std::runtime_error("math record nesting limit");auto k=byte();if(k>static_cast<unsigned>(Kind::fenced))throw std::runtime_error("invalid math record kind");auto len=num();if(len>s.size()-i)throw std::runtime_error("truncated math text");Node n{static_cast<Kind>(k),std::string(s.substr(i,len)),{}};i+=len;auto children=num();if(children>65536)throw std::runtime_error("math record child limit");for(size_t j=0;j<children;++j)n.children.push_back(node(depth+1));return n;}
};
}
void validate(const Node& n){size_t count=0;validate_impl(n,0,count);}
Box typeset(const Node& n,double size,const Measure& measure){validate(n);if(!measure||!std::isfinite(size)||size<=0||size>144)throw std::runtime_error("invalid math size");return make(n,size,measure);}
std::string mathml(const Formula& f){validate(f.root);return "<math xmlns=\"http://www.w3.org/1998/Math/MathML\""+std::string(f.display?" display=\"block\"":"")+">"+markup(f.root)+"</math>";}
std::string mathml_document(const std::vector<Formula>& f){if(f.empty())throw std::runtime_error("no semantic math records");if(f.size()==1)return mathml(f[0])+"\n";std::string s="<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>Mathematics</title></head><body>";for(auto& x:f)s+=mathml(x);return s+"</body></html>\n";}
std::string linear(const Node& n){if(n.children.empty())return n.text;auto c=[&](size_t i){return linear(n.children.at(i));};switch(n.kind){case Kind::fraction:case Kind::stack:return "("+c(0)+")/("+c(1)+")";case Kind::radical:return "√("+c(0)+")";case Kind::root:return "root("+c(1)+","+c(0)+")";case Kind::sub:return c(0)+"_("+c(1)+")";case Kind::sup:return c(0)+"^("+c(1)+")";case Kind::subsup:return c(0)+"_("+c(1)+")^("+c(2)+")";default:{std::string s;for(auto& x:n.children)s+=linear(x);return s;}}}
std::string encode_comments(const std::vector<Formula>& fs){
    if(fs.size()>4096)throw std::runtime_error("math formula count limit");
    std::string out;const char* hex="0123456789ABCDEF";
    for(auto& f:fs){validate(f.root);std::string data(1,f.display?1:0);pack(data,f.root);out+="%%QuoinMath: 1\n";for(size_t i=0;i<data.size();i+=60){out+="%%QuoinMathData: ";for(size_t j=i;j<std::min(i+60,data.size());++j){unsigned char c=data[j];out+=hex[c>>4];out+=hex[c&15];}out+='\n';}out+="%%QuoinMathEnd\n";if(out.size()>16*limit)throw std::runtime_error("math metadata limit");}return out;
}
std::vector<Formula> decode_comments(std::string_view ps){
    std::vector<Formula> out;std::string data;bool active=false;size_t total=0;auto hex=[](char c)->unsigned{if(c>='0'&&c<='9')return c-'0';if(c>='A'&&c<='F')return c-'A'+10;throw std::runtime_error("invalid math record hex");};
    while(!ps.empty()){auto p=ps.find('\n');auto line=ps.substr(0,p);ps=p==ps.npos?std::string_view{}:ps.substr(p+1);if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(line.starts_with("%%QuoinMath:")){if(active||line!="%%QuoinMath: 1")throw std::runtime_error("unsupported or nested math record");active=true;data.clear();}
        else if(line.starts_with("%%QuoinMathData: ")){auto h=line.substr(17);if(!active||h.size()%2||h.size()>120)throw std::runtime_error("invalid math record data");for(size_t i=0;i<h.size();i+=2)data+=char((hex(h[i])<<4)|hex(h[i+1]));if(data.size()>limit|| (total+=h.size())>16*limit)throw std::runtime_error("math record size limit");}
        else if(line=="%%QuoinMathEnd"){if(!active)throw std::runtime_error("orphan math record end");Reader r{data};auto display=r.byte();if(display>1)throw std::runtime_error("invalid math display flag");auto n=r.node(0);if(r.i!=data.size())throw std::runtime_error("trailing math record data");validate(n);if(out.size()>=4096)throw std::runtime_error("math formula count limit");out.push_back({std::move(n),display!=0});active=false;}
        else if(active)throw std::runtime_error("interrupted math record");
    }if(active)throw std::runtime_error("unterminated math record");return out;
}
}
