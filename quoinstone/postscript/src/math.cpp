#include <postscript/math.hpp>
#include <algorithm>
#include <cmath>
#include <charconv>
#include <initializer_list>
#include "math_layout.hpp"
#include <cstdint>
#include <stdexcept>

namespace quoinstone::postscript::math {
namespace {
constexpr size_t limit=1024*1024;
bool one_of(std::string_view value,std::initializer_list<std::string_view> values) {
    return std::find(values.begin(),values.end(),value)!=values.end();
}
void validate_text(std::string_view text) {
    for(size_t i=0;i<text.size();){
        unsigned char c=text[i++];size_t k=c<128?0:c>=0xC2&&c<=0xDF?1:c>=0xE0&&c<=0xEF?2:c>=0xF0&&c<=0xF4?3:99;
        if(k>text.size()-i||(c<32&&c!=9&&c!=10&&c!=13))throw std::runtime_error("invalid math text");
        for(size_t j=0;j<k;++j){unsigned char b=text[i++];if((b&0xC0)!=0x80||(j==0&&((c==0xE0&&b<0xA0)||(c==0xED&&b>=0xA0)||(c==0xF0&&b<0x90)||(c==0xF4&&b>=0x90)))||(c==0xEF&&j==1&&static_cast<unsigned char>(text[i-2])==0xBF&&b>=0xBE))throw std::runtime_error("invalid math UTF-8 or XML character");}
    }
}
double mu(std::string_view text) {
    double n=0; auto r=std::from_chars(text.data(),text.data()+text.size(),n);
    if(r.ec!=std::errc{}||r.ptr!=text.data()+text.size()||!std::isfinite(n)||std::abs(n)>180)
        throw std::runtime_error("invalid math spacing");
    return n;
}
Style parse_style(std::string_view text) {
    if(text=="display")return Style::display;
    if(text=="text")return Style::text;
    if(text=="script")return Style::script;
    if(text=="scriptscript")return Style::scriptscript;
    throw std::runtime_error("invalid math style");
}
AtomClass parse_class(std::string_view text) {
    const std::string_view names[]{"ord","op","bin","rel","open","close","punct","inner"};
    for(unsigned i=0;i<8;++i)if(names[i]==text)return AtomClass(i);
    throw std::runtime_error("invalid math atom class");
}
unsigned record_version(const Node& n) {
    if(n.kind==Kind::annotation)return 3;
    unsigned version=n.kind>Kind::fenced?2:1;
    for(const auto& child:n.children)version=std::max(version,record_version(child));
    return version;
}
void validate_impl(const Node& n,size_t depth,size_t& count,size_t& bytes,Kind parent) {
    if(depth>128||++count>65536||n.text.size()>limit-bytes)throw std::runtime_error("math tree limit");
    bytes+=n.text.size();
    size_t min=0,max=0;bool payload=false;
    switch(n.kind) {
    case Kind::row:max=65536;break;
    case Kind::fraction:case Kind::stack:case Kind::sub:case Kind::sup:case Kind::root:min=max=2;break;
    case Kind::subsup:case Kind::fenced:min=max=3;break;
    case Kind::radical:min=max=1;break;
    case Kind::identifier:case Kind::number:case Kind::oper:case Kind::text:case Kind::large_operator:
        payload=true;if(n.text.empty())throw std::runtime_error("empty math atom");break;
    case Kind::rule_fraction:min=max=2;payload=true;
        {double width=0;auto r=std::from_chars(n.text.data(),n.text.data()+n.text.size(),width);
        if(r.ec!=std::errc{}||r.ptr!=n.text.data()+n.text.size()||!std::isfinite(width)||width<0||width>144)throw std::runtime_error("invalid fraction rule thickness");}break;
    case Kind::variant:min=max=1;payload=true;if(!one_of(n.text,{"normal","bold","italic","bold-italic","double-struck","script","fraktur","sans-serif","monospace"}))throw std::runtime_error("invalid mathematical alphabet");break;
    case Kind::style:min=max=1;payload=true;(void)parse_style(n.text);break;
    case Kind::style_switch:payload=true;(void)parse_style(n.text);if(parent!=Kind::row)throw std::runtime_error("orphan math style declaration");break;
    case Kind::atom_class:min=max=1;payload=true;(void)parse_class(n.text);break;
    case Kind::limits:min=max=1;payload=true;
        if(!one_of(n.text,{"limits","nolimits","displaylimits"}))throw std::runtime_error("invalid limits policy");
        break;
    case Kind::annotation:min=max=2;payload=true;
        if(!one_of(n.text,{"overset","underset","stackrel"}))throw std::runtime_error("invalid math annotation");
        break;
    case Kind::space:payload=true;(void)mu(n.text);break;
    case Kind::choice:min=max=4;break;
    case Kind::accent:min=max=1;payload=true;
        if(!one_of(n.text,{"hat","widehat","tilde","widetilde","vec","dot","ddot","bar","overline","underline","overbrace","underbrace"}))throw std::runtime_error("unknown math accent");
        break;
    case Kind::table:min=1;max=256;payload=true;
        if(n.text.empty()||n.text.size()>64||!std::all_of(n.text.begin(),n.text.end(),[](char c){return c=='l'||c=='c'||c=='r';}))throw std::runtime_error("invalid math column alignment");
        for(const auto& row:n.children)if(row.kind!=Kind::table_row||row.children.size()!=n.text.size())throw std::runtime_error("nonrectangular math table");
        break;
    case Kind::numbered:min=max=1;payload=true;if(n.text.empty()||n.text.size()>128)throw std::runtime_error("invalid equation number");break;
    case Kind::table_row:min=1;max=64;payload=true;if(n.text.size()>128)throw std::runtime_error("invalid equation row number");if(parent!=Kind::table)throw std::runtime_error("orphan math table row");break;
    default:throw std::runtime_error("unknown math node");
    }
    if(n.children.size()<min||n.children.size()>max||(!payload&&!n.text.empty()))throw std::runtime_error("invalid math arity");
    validate_text(n.text);
    if(n.kind==Kind::fenced){for(auto i:{0u,2u})if(n.children[i].kind!=Kind::oper&&!(n.children[i].kind==Kind::row&&n.children[i].children.empty()))throw std::runtime_error("invalid fence delimiter");}
    for(const auto& c:n.children)validate_impl(c,depth+1,count,bytes,n.kind);
    if(n.kind==Kind::limits&&atom_class(n.children[0])!=AtomClass::op)throw std::runtime_error("limits require operator atom");
}
std::string xml(std::string_view s){std::string o;for(char c:s){switch(c){case '&':o+="&amp;";break;case '<':o+="&lt;";break;case '>':o+="&gt;";break;case '\r':o+="&#13;";break;default:o+=c;}}return o;}
std::string markup(const Node& n,MathStyle st,std::string_view variant={}) {
    auto children=[&](MathStyle style){std::string out;for(auto&c:n.children)out+=markup(c,style,variant);return out;};
    auto wrap=[](std::string_view tag,std::string body,std::string attrs={}){return "<"+std::string(tag)+attrs+">"+body+"</"+std::string(tag)+">";};
    switch(n.kind) {
    case Kind::row:{
        std::string out;
        for(auto item:detail::row_plan(n,st)){
            auto rendered=(item.before!=0?"<mspace width=\""+std::to_string(item.before/18.)+"em\"/>":std::string{})+markup(n.children[item.index],item.style,variant);
            if(item.style.level!=st.level){
                auto level=item.style.level;
                rendered=wrap("mstyle",rendered," displaystyle=\""+std::string(level==Style::display?"true":"false")+"\" scriptlevel=\""+std::to_string(level==Style::script?1:level==Style::scriptscript?2:0)+"\"");
            }
            out+=rendered;
        }
        return wrap("mrow",out);
    }
    case Kind::style_switch:throw std::runtime_error("orphan math style declaration");
    case Kind::identifier:return wrap("mi",xml(detail::variant_text(n.text,variant)),variant.empty()?"":variant=="italic"?" mathvariant=\"italic\"":" mathvariant=\"normal\"");
    case Kind::number:return wrap("mn",xml(detail::variant_text(n.text,variant)));
    case Kind::oper:return wrap("mo",xml(n.text)," lspace=\"0em\" rspace=\"0em\"");
    case Kind::text:return wrap("mtext",xml(n.text));
    case Kind::large_operator:return wrap("mo",xml(n.text)," largeop=\"true\" movablelimits=\"false\" lspace=\"0em\" rspace=\"0em\"");
    case Kind::variant:return wrap("mstyle",markup(n.children[0],st,n.text)," mathvariant=\""+xml(n.text)+"\"");
    case Kind::style:{
        auto level=parse_style(n.text);auto child=markup(n.children[0],{level,false},variant);
        auto scriptlevel=level==Style::script?1:level==Style::scriptscript?2:0;
        return wrap("mstyle",child," displaystyle=\""+std::string(level==Style::display?"true":"false")+"\" scriptlevel=\""+std::to_string(scriptlevel)+"\"");
    }
    case Kind::atom_class:return wrap("mrow",children(st));
    case Kind::limits:return markup(n.children[0],st,variant);
    case Kind::space:{auto length=std::to_string(mu(n.text)/18)+"em";
        return mu(n.text)<0?"<mpadded width=\""+length+"\"><mrow/></mpadded>":"<mspace width=\""+length+"\"/>";}
    case Kind::choice:return markup(n.children[static_cast<unsigned>(st.level)],st,variant);
    case Kind::fraction:case Kind::stack:case Kind::rule_fraction:
        return wrap("mfrac",markup(n.children[0],fraction_style(st,false),variant)+markup(n.children[1],fraction_style(st,true),variant),n.kind==Kind::stack?" linethickness=\"0\"":n.kind==Kind::rule_fraction?" linethickness=\""+xml(n.text)+"pt\"":"");
    case Kind::radical:return wrap("msqrt",markup(n.children[0],{st.level,true},variant));
    case Kind::root:return wrap("mroot",markup(n.children[0],{st.level,true},variant)+markup(n.children[1],{Style::scriptscript,false},variant));
    case Kind::fenced:{
        auto fence=[&](const Node& d){return d.text.empty()?std::string{}:wrap("mo",xml(d.text)," fence=\"true\" stretchy=\"true\"");};
        return wrap("mrow",fence(n.children[0])+markup(n.children[1],st,variant)+fence(n.children[2]));
    }
    case Kind::sub:case Kind::sup:case Kind::subsup:{
        bool lim=uses_limits(n.children[0],st);
        auto tag=n.kind==Kind::sub?(lim?"munder":"msub"):n.kind==Kind::sup?(lim?"mover":"msup"):(lim?"munderover":"msubsup");
        std::string out=markup(n.children[0],st,variant);
        if(n.kind!=Kind::sup)out+=markup(n.children[1],script_style(st,true),variant);
        if(n.kind!=Kind::sub)out+=markup(n.children[n.kind==Kind::sup?1:2],script_style(st,false),variant);
        return wrap(tag,std::move(out));
    }
    case Kind::annotation:{
        bool under=n.text=="underset";
        return wrap(under?"munder":"mover",markup(n.children[0],st,variant)+
            markup(n.children[1],script_style(st,under),variant),under?" accentunder=\"false\"":" accent=\"false\"");
    }
    case Kind::accent:{
        std::string glyph=n.text=="hat"||n.text=="widehat"?"^":n.text=="tilde"||n.text=="widetilde"?"~":n.text=="vec"?"→":n.text=="dot"?"˙":n.text=="ddot"?"¨":n.text=="overbrace"?"⏞":n.text=="underbrace"?"⏟":"¯";
        bool under=n.text=="underline"||n.text=="underbrace",stretchy=one_of(n.text,{"widehat","widetilde","vec","overline","underline","overbrace","underbrace"});
        return wrap(under?"munder":"mover",markup(n.children[0],{st.level,true},variant)+wrap("mo",glyph,stretchy?" stretchy=\"true\"":" stretchy=\"false\""),under?" accentunder=\"true\"":" accent=\"true\"");
    }
    case Kind::numbered:return wrap("mtable",wrap("mtr",wrap("mtd",markup(n.children[0],st,variant))+wrap("mtd",wrap("mtext","("+xml(n.text)+")")))," columnalign=\"center right\"");
    case Kind::table:{
        std::string align;for(char c:n.text){if(!align.empty())align+=' ';align+=c=='l'?"left":c=='r'?"right":"center";}
        bool numbered=std::any_of(n.children.begin(),n.children.end(),[](auto& r){return !r.text.empty();});
        if(numbered)align+=" right";
        std::string rows;for(auto& r:n.children){std::string cells;for(auto& c:r.children)cells+=wrap("mtd",markup(c,{st.level==Style::display?Style::text:st.level,false},variant));if(numbered)cells+=wrap("mtd",r.text.empty()?"":wrap("mtext","("+xml(r.text)+")"));rows+=wrap("mtr",cells);}
        return wrap("mtable",rows," columnalign=\""+align+"\"");
    }
    case Kind::table_row:{std::string out;for(auto& c:n.children)out+=wrap("mtd",markup(c,st,variant));return wrap("mtr",out);}
    }
    throw std::runtime_error("unknown math node");
}
void u32(std::string& o,size_t value){if(value>limit)throw std::runtime_error("math record limit");for(int i=3;i>=0;--i)o+=char(value>>(8*i));}
void pack(std::string& o,const Node& n){o+=char(n.kind);u32(o,n.text.size());o+=n.text;u32(o,n.children.size());if(o.size()>limit)throw std::runtime_error("math record limit");for(auto&c:n.children)pack(o,c);}
struct Reader{std::string_view s;size_t i=0,count=0;unsigned version=1;
    unsigned byte(){if(i==s.size())throw std::runtime_error("truncated math record");return static_cast<unsigned char>(s[i++]);}
    size_t num(){size_t n=0;for(int j=0;j<4;++j)n=(n<<8)|byte();if(n>limit)throw std::runtime_error("math record limit");return n;}
    Node node(size_t depth){if(depth>128||++count>65536)throw std::runtime_error("math record nesting limit");auto k=byte();if(k>static_cast<unsigned>(version==1?Kind::fenced:version==2?Kind::variant:Kind::annotation))throw std::runtime_error("invalid math record kind");auto len=num();if(len>s.size()-i)throw std::runtime_error("truncated math text");Node n{static_cast<Kind>(k),std::string(s.substr(i,len)),{}};i+=len;auto children=num();if(children>65536)throw std::runtime_error("math record child limit");for(size_t j=0;j<children;++j)n.children.push_back(node(depth+1));return n;}
};
}
FontParameters FontParameters::defaults(){
    FontParameters p;auto& c=p.constants;
    c[1]=.23;c[4]=.25;c[5]=.35;c[6]=.05;c[7]=.5;c[8]=.45;c[9]=.1;c[10]=.2;c[11]=.15;c[12]=.3;c[13]=.05;
    c[14]=.15;c[15]=.6;c[16]=.15;c[17]=.6;
    c[18]=.45;c[19]=.6;c[20]=.45;c[21]=.6;c[22]=.2;c[23]=.3;
    c[28]=.5;c[29]=.65;c[30]=.5;c[31]=.65;c[32]=.14;c[33]=.22;c[34]=.045;c[35]=.14;c[36]=.22;
    c[39]=.08;c[40]=.045;c[41]=.05;c[42]=.08;c[43]=.045;c[44]=.05;c[45]=.08;c[46]=.12;c[47]=.045;c[48]=.05;
    return p;
}
void validate(const Node& n){size_t count=0,bytes=0;validate_impl(n,0,count,bytes,Kind::identifier);}
namespace {
AtomClass nucleus_class(const Node& n) {
    switch(n.kind){
    case Kind::atom_class:return parse_class(n.text);
    case Kind::large_operator:return AtomClass::op;
    case Kind::fraction:case Kind::stack:case Kind::rule_fraction:case Kind::fenced:case Kind::table:return AtomClass::inner;
    case Kind::oper:
        if(one_of(n.text,{"+","-","−","×","·","*","÷","±","∓","∗","∪","∩","⊕","⊗","∧","∨","∖"}))return AtomClass::bin;
        if(one_of(n.text,{"=","<",">","≤","≥","≠","≈","≡","→","←","↔","∈","∉","⊂","⊆","∼","∝","⇒","⇔","⇐","↦","⊃","⊇"}))return AtomClass::rel;
        if(one_of(n.text,{"(","[","{","⟨"}))return AtomClass::open;
        if(one_of(n.text,{")","]","}","⟩"}))return AtomClass::close;
        if(one_of(n.text,{",",";"}))return AtomClass::punct;
        if(one_of(n.text,{"∑","∏","∫","∮","⋃","⋂"}))return AtomClass::op;
        break;
    default:break;
    }return AtomClass::ord;
}
}
AtomClass atom_class(const Node& n) {
    const Node* base=&n;
    bool annotated=false;
    for(unsigned depth=0;depth<=128;++depth){
        switch(base->kind){
        case Kind::annotation:
            if(base->text=="stackrel")return AtomClass::rel;
            annotated=true;
            break;
        case Kind::row:
            // A braced single atom retains its class inside an annotation.
            if(!annotated||base->children.size()!=1)return AtomClass::ord;
            break;
        case Kind::sub:case Kind::sup:case Kind::subsup:case Kind::style:case Kind::variant:case Kind::limits:
            break;
        default:{
            auto cls=nucleus_class(*base);
            return !annotated||cls==AtomClass::bin||cls==AtomClass::rel?cls:AtomClass::ord;
        }
        }
        if(base->children.empty())break;
        base=&base->children.front();
    }
    return AtomClass::ord;
}
MathStyle script_style(MathStyle p,bool sub){return {p.level<=Style::text?Style::script:Style::scriptscript,sub||p.cramped};}
MathStyle fraction_style(MathStyle p,bool den){return {p.level==Style::display?Style::text:p.level==Style::text?Style::script:Style::scriptscript,den||p.cramped};}
bool uses_limits(const Node& n,MathStyle st){
    if(n.kind==Kind::accent&&(n.text=="overbrace"||n.text=="underbrace"))return true;
    if(n.kind==Kind::limits)return n.text=="limits"||(n.text=="displaylimits"&&st.level==Style::display);
    if(n.kind==Kind::style)return !n.children.empty()&&uses_limits(n.children[0],{parse_style(n.text),false});
    if(n.kind==Kind::atom_class)return atom_class(n)==AtomClass::op&&st.level==Style::display;
    return atom_class(n)==AtomClass::op&&st.level==Style::display&&n.text!="∫"&&n.text!="∮";
}
Box typeset(const Node& n,double size,const Measure& measure){return typeset(Formula{n,false},size,measure);}
Box typeset(const Formula& f,double size,const Measure& measure,const FontServices& font){
    validate(f.root);
    if(!measure&&!font.glyphs&&!font.styled_glyphs)throw std::runtime_error("missing math glyph measurement");
    if(!std::isfinite(size)||size<=0||size>144)throw std::runtime_error("invalid math size");
    return detail::Builder(measure,font,size).make(f.root,{f.display?Style::display:Style::text,false});
}
std::string mathml(const Formula& f){validate(f.root);return "<math xmlns=\"http://www.w3.org/1998/Math/MathML\""+std::string(f.display?" display=\"block\"":"")+">"+markup(f.root,{f.display?Style::display:Style::text,false})+"</math>";}
std::string mathml_document(const std::vector<Formula>& f){if(f.empty())throw std::runtime_error("no semantic math records");if(f.size()==1)return mathml(f[0])+"\n";std::string s="<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>Mathematics</title></head><body>";for(auto& x:f){s+=mathml(x);if(s.size()>64*limit)throw std::runtime_error("MathML output size limit");}return s+"</body></html>\n";}
namespace {
std::string linear_impl(const Node& n,MathStyle st,std::string_view variant={}) {
    auto c=[&](size_t i){return linear_impl(n.children.at(i),st,variant);};
    if(n.kind==Kind::space)return mu(n.text)>0?" ":"";
    if(n.kind==Kind::row){std::string out;for(auto item:detail::row_plan(n,st))out+=linear_impl(n.children[item.index],item.style,variant);return out;}
    if(n.kind==Kind::style_switch)return {};
    if(n.kind==Kind::style)return linear_impl(n.children[0],{parse_style(n.text),false},variant);
    if(n.kind==Kind::variant)return linear_impl(n.children[0],st,n.text);
    if(n.kind==Kind::choice)return c(static_cast<unsigned>(st.level));
    if(n.kind==Kind::accent)return n.text+"("+c(0)+")";
    if(n.kind==Kind::numbered)return c(0)+" ("+n.text+")";
    if(n.children.empty())return n.kind==Kind::number||n.kind==Kind::identifier?detail::variant_text(n.text,variant):n.text;
    switch(n.kind){
    case Kind::fraction:case Kind::stack:case Kind::rule_fraction:return "("+linear_impl(n.children[0],fraction_style(st,false),variant)+")/("+linear_impl(n.children[1],fraction_style(st,true),variant)+")";
    case Kind::radical:return "√("+c(0)+")";
    case Kind::root:return "root("+linear_impl(n.children[1],{Style::scriptscript,false},variant)+","+c(0)+")";
    case Kind::annotation:return n.text+"("+linear_impl(n.children[1],script_style(st,n.text=="underset"),variant)+","+c(0)+")";
    case Kind::sub:return c(0)+"_("+linear_impl(n.children[1],script_style(st,true),variant)+")";
    case Kind::sup:return c(0)+"^("+linear_impl(n.children[1],script_style(st,false),variant)+")";
    case Kind::subsup:return c(0)+"_("+linear_impl(n.children[1],script_style(st,true),variant)+")^("+linear_impl(n.children[2],script_style(st,false),variant)+")";
    default:{std::string s;for(size_t i=0;i<n.children.size();++i){if(i&&(n.kind==Kind::table||n.kind==Kind::table_row))s+=n.kind==Kind::table?"; ":", ";s+=c(i);}if(n.kind==Kind::table_row&&!n.text.empty())s+=" ("+n.text+")";return s;}
    }
}
}
std::string linear(const Node& n){validate(n);return linear_impl(n,{Style::text,false});}
std::string linear(const Formula& f){validate(f.root);return linear_impl(f.root,{f.display?Style::display:Style::text,false});}
std::string encode_comments(const std::vector<Formula>& fs){
    if(fs.size()>4096)throw std::runtime_error("math formula count limit");
    std::string out;const char* hex="0123456789ABCDEF";
    for(auto& f:fs){validate(f.root);std::string data(1,f.display?1:0);pack(data,f.root);out+="%%QuoinMath: "+std::to_string(record_version(f.root))+"\n";for(size_t i=0;i<data.size();i+=60){out+="%%QuoinMathData: ";for(size_t j=i;j<std::min(i+60,data.size());++j){unsigned char c=data[j];out+=hex[c>>4];out+=hex[c&15];}out+='\n';}out+="%%QuoinMathEnd\n";if(out.size()>16*limit)throw std::runtime_error("math metadata limit");}return out;
}
std::vector<Formula> decode_comments(std::string_view ps){
    std::vector<Formula> out;std::string data;bool active=false;size_t total=0;unsigned version=1;auto hex=[](char c)->unsigned{if(c>='0'&&c<='9')return c-'0';if(c>='A'&&c<='F')return c-'A'+10;throw std::runtime_error("invalid math record hex");};
    while(!ps.empty()){auto p=ps.find('\n');auto line=ps.substr(0,p);ps=p==ps.npos?std::string_view{}:ps.substr(p+1);if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(line.starts_with("%%QuoinMath:")){if(active||!one_of(line,{"%%QuoinMath: 1","%%QuoinMath: 2","%%QuoinMath: 3"}))throw std::runtime_error("unsupported or nested math record");version=line.back()-'0';active=true;data.clear();}
        else if(line.starts_with("%%QuoinMathData: ")){auto h=line.substr(17);if(!active||h.size()%2||h.size()>120)throw std::runtime_error("invalid math record data");for(size_t i=0;i<h.size();i+=2)data+=char((hex(h[i])<<4)|hex(h[i+1]));if(data.size()>limit|| (total+=h.size())>16*limit)throw std::runtime_error("math record size limit");}
        else if(line=="%%QuoinMathEnd"){if(!active)throw std::runtime_error("orphan math record end");Reader r{data,0,0,version};auto display=r.byte();if(display>1)throw std::runtime_error("invalid math display flag");auto n=r.node(0);if(r.i!=data.size())throw std::runtime_error("trailing math record data");validate(n);if(out.size()>=4096)throw std::runtime_error("math formula count limit");out.push_back({std::move(n),display!=0});active=false;}
        else if(active)throw std::runtime_error("interrupted math record");
    }if(active)throw std::runtime_error("unterminated math record");return out;
}
}
