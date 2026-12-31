#include <quoinstone/document.hpp>
#include <quoinstone/math.hpp>
#include <quoinstone/svg.hpp>
#include "format_io.hpp"
#include "consolidation.hpp"
#include "script_job.hpp"
#include "token_machine.hpp"
#include <libmeta/ParametricMacros.hpp>
#include <libmeta/Unquote.hpp>
#include <libmeta/StageBased.hpp>
#include <libfront/ASTVerifier.hpp>
#include <libfront/ASTSerializer.hpp>
#include <librepair/EditDistance.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <set>
#include <sstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <utility>

namespace quoinstone::document {
namespace m=firestone::meta;
namespace f=firestone::front;
namespace {
Syntax form(std::string n,m::SyntaxList c={}) {return Syntax::form(std::move(n),std::move(c));}
std::string text(const Syntax& n){if(n.kind==m::SyntaxKind::atom||n.kind==m::SyntaxKind::identifier)return n.text;std::string s;for(auto&c:n.children)s+=text(c);return s;}
std::string trim(std::string s){auto a=s.find_first_not_of(" \r\n\t");if(a==s.npos)return {};return s.substr(a,s.find_last_not_of(" \r\n\t")-a+1);}
bool safe_name(const std::string& s){return !s.empty()&&s.size()<=128&&std::all_of(s.begin(),s.end(),[](unsigned char c){return std::isalnum(c)||c=='-'||c=='_'||c==':'||c=='.';});}
class DrawingSource {
public:
    explicit DrawingSource(std::string_view body):body_(body){}
    void read(graphics::Drawing& drawing) {
        using namespace graphics;
        Path path;
        space();
        while (!body_.empty()) {
            const auto operation=word();
            if (operation=="move") {
                const auto p=point();
                path.move_to(p.x,p.y);
            } else if (operation=="line") {
                const auto p=point();
                path.line_to(p.x,p.y);
            } else if (operation=="cubic") {
                const auto first=point(), second=point(), end=point();
                path.cubic_to(first.x,first.y,second.x,second.y,end.x,end.y);
            } else if (operation=="close") {
                path.close();
            } else if (operation=="rect") {
                const auto origin=point();
                const auto width=number(), height=number();
                if (width<0 || height<0) throw std::invalid_argument("negative drawing rectangle extent");
                auto rect=Path::rectangle(origin.x,origin.y,width,height);
                path.segments.insert(path.segments.end(),rect.segments.begin(),rect.segments.end());
            } else if (operation=="fill" || operation=="eofill") {
                const auto rule=operation=="fill"?FillRule::nonzero:FillRule::even_odd;
                drawing.operations.push_back(Paint{std::exchange(path,{}),color(),{},rule});
            } else if (operation=="stroke") {
                drawing.operations.push_back(Paint{std::exchange(path,{}),{},stroke()});
            } else if (operation=="fillstroke" || operation=="eofillstroke") {
                const auto rule=operation=="fillstroke"?FillRule::nonzero:FillRule::even_odd;
                const auto fill=color();
                drawing.operations.push_back(Paint{std::exchange(path,{}),fill,stroke(),rule});
            } else if (operation=="clip" || operation=="eoclip") {
                const auto rule=operation=="clip"?FillRule::nonzero:FillRule::even_odd;
                drawing.operations.push_back(Clip{std::exchange(path,{}),rule});
            } else if (operation=="save") {
                drawing.operations.push_back(Save{});
            } else if (operation=="restore") {
                drawing.operations.push_back(Restore{});
            } else if (operation=="transform") {
                drawing.operations.push_back(Transform{number(),number(),number(),number(),number(),number()});
            } else if (operation=="text") {
                const auto origin=point();
                const auto size=number();
                const auto ink=color();
                drawing.operations.push_back(Text{origin,label(),size,ink});
            } else {
                throw std::invalid_argument("unknown drawing operation: "+std::string(operation));
            }
            if (drawing.operations.size()>Drawing::max_operations || path.segments.size()>Drawing::max_segments)
                throw std::length_error("drawing operation or path segment limit");
            space();
            if (body_.empty()) break;
            if (body_.front()!=';') throw std::invalid_argument("expected ';' between drawing operations");
            body_.remove_prefix(1);
            space();
        }
        if (!path.segments.empty()) throw std::invalid_argument("unpainted drawing path");
    }

private:
    std::string_view body_;

    void space() { body_.remove_prefix(std::min(body_.size(),body_.find_first_not_of(" \t\r\n"))); }
    std::string_view word() {
        space();
        auto value=body_.substr(0,body_.find_first_of(" \t\r\n;{}"));
        body_.remove_prefix(value.size());
        return value;
    }
    double number() {
        auto input=word();
        if (input.starts_with('+')) {
            input.remove_prefix(1);
            if (input.starts_with('-')) throw std::invalid_argument("invalid drawing number");
        }
        if (input.empty()) throw std::invalid_argument("expected drawing number");
        double value;
        const auto result=std::from_chars(input.data(),input.data()+input.size(),value);
        if (result.ec!=std::errc{} || result.ptr!=input.data()+input.size())
            throw std::invalid_argument("invalid drawing number");
        return value;
    }
    graphics::Point point() { return {number(),number()}; }
    graphics::Color color() { return {number(),number(),number()}; }
    graphics::Stroke stroke() {
        const auto width=number();
        graphics::Stroke result{color(),width};
        space();
        if(!body_.empty()&&body_.front()!=';'){
            if(word()!="miter")throw std::invalid_argument("expected drawing stroke miter or ';'");
            result.miter_limit=number();
        }
        return result;
    }
    std::string label() {
        space();
        if (body_.empty() || body_.front()!='{') throw std::invalid_argument("expected braced drawing label");
        body_.remove_prefix(1);
        std::string text;
        size_t depth=1;
        while (!body_.empty()) {
            auto ch=body_.front();
            body_.remove_prefix(1);
            if (ch=='\\') {
                if (body_.empty() || std::string_view("{}\\%#&_$ ").find(body_.front())==std::string_view::npos)
                    throw std::invalid_argument("unsupported drawing label escape");
                ch=body_.front();
                body_.remove_prefix(1);
            } else if (ch=='{') {
                ++depth;
            } else if (ch=='}' && --depth==0) {
                return text;
            }
            text+=ch;
            if (text.size()>graphics::Drawing::max_text_bytes) throw std::length_error("drawing text limit");
        }
        throw std::invalid_argument("unclosed drawing label");
    }
};
Syntax svg_drawing(const graphics::Drawing& drawing){
    using namespace graphics;
    std::ostringstream body;
    body.imbue(std::locale::classic());
    body<<std::setprecision(std::numeric_limits<double>::max_digits10);
    auto point=[&](Point p){body<<' '<<p.x<<' '<<p.y;};
    auto color=[&](Color c){body<<' '<<c.red<<' '<<c.green<<' '<<c.blue;};
    for(const auto& operation:drawing.operations){
        const auto& paint=std::get<Paint>(operation);
        for(const auto& segment:paint.path.segments){
            if(const auto* move=std::get_if<MoveTo>(&segment)){body<<"move";point(move->point);}
            else if(const auto* line=std::get_if<LineTo>(&segment)){body<<"line";point(line->point);}
            else if(const auto* curve=std::get_if<CubicTo>(&segment)){
                body<<"cubic";point(curve->first);point(curve->second);point(curve->end);
            }else body<<"close";
            body<<';';
        }
        if(paint.fill){
            body<<(paint.rule==FillRule::even_odd?"eofill":"fill");
            if(paint.stroke)body<<"stroke";
            color(*paint.fill);
        }else body<<"stroke";
        if(paint.stroke){
            body<<' '<<paint.stroke->width;
            color(paint.stroke->color);
            body<<" miter "<<paint.stroke->miter_limit;
        }
        body<<';';
    }
    auto dimension=[](double length){return Syntax::atom(std::to_string(texlayout::from_bp(length)));};
    return form("drawing",{dimension(drawing.width),dimension(drawing.height),dimension(drawing.depth),Syntax::atom(body.str())});
}
using OriginKey=std::pair<m::SyntaxKind,std::string>;
using OriginMap=std::map<OriginKey,std::optional<f::Span>>;
struct Reader {
    const Tokens& ts; const std::map<std::string,size_t>& arities, ext;
    const std::map<std::string,std::string>& envs;bool declarations;
    ScriptJob& scripts;
    size_t i=0,depth=0,math_depth=0;
    OriginMap origins{};
    void remember(const Syntax& n,std::size_t begin,std::size_t end){
        auto [it,inserted]=origins.emplace(OriginKey{n.kind,n.text},std::nullopt);
        if(!inserted){it->second.reset();return;}
        if(begin>=end||end>ts.size())return;
        const auto& first=ts[begin];if(!first.original||first.file.empty())return;
        std::size_t finish=first.offset;
        for(auto j=begin;j<end;++j){
            const auto& t=ts[j];
            if(!t.original||t.file!=first.file||t.offset<finish||t.end<t.offset)return;
            finish=t.end;
        }
        it->second=f::Span{first.file,first.offset,finish};
    }

    bool is(const Token& t,std::string_view s){return t.cat==Cat::control&&t.text==s;}
    const Token& take(){if(i==ts.size())throw SourceError(ts.empty()?0:ts.back().offset,"unexpected end of document");return ts[i++];}
    void spaces(){while(i<ts.size()&&ts[i].cat==Cat::space)++i;}
    Syntax arg(){spaces();const auto&t=take();if(t.cat==Cat::begin){auto v=seq(true,{});return form("group",std::move(v));}if(t.cat==Cat::end)throw SourceError(t,"unexpected group end");--i;return item();}
    Syntax drawing_field() {
        const auto& begin=take();
        if (begin.cat!=Cat::begin) throw SourceError(begin,"expected drawing field");
        std::string value;
        while (true) {
            const auto& token=take();
            if (token.cat==Cat::end) return Syntax::atom(std::move(value));
            if (token.cat!=Cat::other) throw SourceError(token,"invalid drawing field token");
            value+=token.text;
        }
    }
    std::string optional(){spaces();if(i==ts.size()||ts[i].text!="["||ts[i].cat!=Cat::other)return {};++i;std::string s;while(i<ts.size()&&ts[i].text!="]"){if(ts[i].cat==Cat::control)throw SourceError(ts[i],"control sequence in option");s+=ts[i++].text;}if(i==ts.size())throw SourceError(ts.back().offset,"unclosed option");++i;return s;}
    m::SyntaxList seq(bool group,std::string env,std::string_view math={}){
        if(++depth>128)throw SourceError(i<ts.size()?ts[i].offset:0,"document nesting limit");
        bool enter=!math.empty()||env=="equation"||env=="equation*"||(!env.empty()&&envs.contains(env)&&(envs.at(env)=="math"||envs.at(env)=="displaymath"));
        if(enter)++math_depth;
        struct MathScope {size_t& depth;bool entered;~MathScope(){if(entered)--depth;}} scope{math_depth,enter};
        m::SyntaxList out;
        std::size_t run_begin=0,run_end=0;bool merged=false;
        auto finish_run=[&]{if(merged&&!out.empty())remember(out.back(),run_begin,run_end);merged=false;};
        while(i<ts.size()){
            auto&t=ts[i];
            if(t.cat==Cat::end){if(!group)throw SourceError(t,"unmatched closing group");finish_run();++i;--depth;return out;}
            if(!math.empty()&&((math=="$"&&t.cat==Cat::math)||(math!="$"&&is(t,math)))){finish_run();++i;--depth;return out;}
            if(is(t,"end")){if(env.empty())throw SourceError(t,"unexpected end environment");++i;auto n=trim(text(arg()));if(n!=env)throw SourceError(t,"expected end{"+env+"}, got "+n);finish_run();--depth;return out;}
            if(!math.empty()&&(t.cat==Cat::math||is(t,")")||is(t,"]")))throw SourceError(t,"mismatched math delimiter");
            auto begin=i;auto n=item();
            if(n.kind==m::SyntaxKind::atom&&!out.empty()&&out.back().kind==m::SyntaxKind::atom&&math.empty()){
                if(!merged)origins[{out.back().kind,out.back().text}].reset();
                origins[{n.kind,n.text}].reset();
                out.back().text+=n.text;run_end=i;merged=true;
            }else{finish_run();out.push_back(std::move(n));run_begin=begin;run_end=i;}
        }
        finish_run();--depth;if(group||!env.empty()||!math.empty())throw SourceError(ts.empty()?0:ts.back().offset,"unterminated group, environment or math");return out;
    }
    Syntax math_grid(const std::string& env,const std::string& spec,const std::string& mode){
        if(++depth>128)throw SourceError(i<ts.size()?ts[i].offset:0,"math alignment nesting limit");
        ++math_depth;
        struct GridScope{size_t& depth;size_t& math;~GridScope(){--depth;--math;}} guard{depth,math_depth};
        m::SyntaxList rows,cells,field;
        auto finish_cell=[&]{
            if(cells.size()>=64)throw SourceError(i<ts.size()?ts[i].offset:0,"math alignment column limit");
            cells.push_back(form("group",std::move(field)));field.clear();
        };
        auto finish_row=[&]{
            finish_cell();if(rows.size()>=256)throw SourceError(i<ts.size()?ts[i].offset:0,"math alignment row limit");
            rows.push_back(form("math-row",std::move(cells)));cells.clear();
        };
        auto has_material=[&]{return !cells.empty()||std::any_of(field.begin(),field.end(),[](const auto& n){return n.kind!=m::SyntaxKind::atom||!trim(n.text).empty();});};
        bool closed=false;
        while(i<ts.size()){
            const auto& t=ts[i];
            if(is(t,"end")){
                ++i;auto actual=trim(text(arg()));if(actual!=env)throw SourceError(t,"expected end{"+env+"}, got "+actual);
                if(has_material()||rows.empty())finish_row();
                closed=true;break;
            }
            if(t.cat==Cat::align){++i;finish_cell();continue;}
            if(is(t,"\\")){
                ++i;finish_row();spaces();
                if(i<ts.size()&&ts[i].cat==Cat::other&&ts[i].text=="[")throw SourceError(t,"optional math row spacing is unsupported");
                continue;
            }
            field.push_back(item());
        }
        if(!closed)throw SourceError(i?ts[i-1].offset:0,"unterminated math alignment "+env);
        size_t cols=0;for(auto& r:rows)cols=std::max(cols,r.children.size());
        std::string align=spec;
        if(align.empty()){
            if(env=="cases")align="ll";
            else if(env=="gather"||env=="gather*"||env=="gathered")align="c";
            else if(env=="align"||env=="align*"||env=="aligned"||env=="split"){
                if(cols%2)++cols;
                for(size_t j=0;j<cols;++j)align+=j%2?'l':'r';
            }else align.assign(cols,'c');
        }
        if(align.empty()||align.size()>64||!std::all_of(align.begin(),align.end(),[](char c){return c=='l'||c=='c'||c=='r';}))throw SourceError(i?ts[i-1].offset:0,"unsupported math column specification");
        for(auto& row:rows){
            if(row.children.size()>align.size())throw SourceError(i?ts[i-1].offset:0,"too many math alignment columns");
            while(row.children.size()<align.size())row.children.push_back(form("group"));
        }
        m::SyntaxList children{Syntax::atom(align),Syntax::atom(mode)};
        for(auto& row:rows)children.push_back(std::move(row));
        auto table=form("math-table",std::move(children));
        std::string left,right;
        if(env=="pmatrix"){left="(";right=")";}else if(env=="bmatrix"){left="[";right="]";}else if(env=="Bmatrix"){left="{";right="}";}
        else if(env=="vmatrix"){left="|";right="|";}else if(env=="Vmatrix"){left="‖";right="‖";}else if(env=="cases"){left="{";right=".";}
        if(!left.empty())return form("group",{form("left-fence",{Syntax::atom(left)}),std::move(table),form("right-fence",{Syntax::atom(right)})});
        return table;
    }
    std::string nonspace_delimiter(){
        spaces();auto t=take();
        static const std::map<std::string,std::string> named={{"{","{"},{"}","}"},{"langle","⟨"},{"rangle","⟩"},{"lbrace","{"},{"rbrace","}"},{"vert","|"},{"Vert","‖"},{"|","‖"}};
        if(t.cat==Cat::control){auto p=named.find(t.text);if(p!=named.end())return p->second;}
        else if(t.text=="("||t.text==")"||t.text=="["||t.text=="]"||t.text=="|"||t.text=="."||t.text=="<"||t.text==">")return t.text;
        throw SourceError(t,"unsupported math delimiter");
    }
    std::optional<Syntax> optional_math_index(){
        spaces();if(i==ts.size()||ts[i].cat!=Cat::other||ts[i].text!="[")return std::nullopt;
        ++i;m::SyntaxList value;
        while(i<ts.size()){
            if(ts[i].cat==Cat::other&&ts[i].text=="]"){++i;return form("group",std::move(value));}
            value.push_back(item());
        }
        throw SourceError(ts.empty()?0:ts.back().offset,"unclosed radical index");
    }
    Syntax item(){
        auto begin=i;auto result=item_value();remember(result,begin,i);return result;
    }
    Syntax item_value(){
        if(++depth>128)throw SourceError(i<ts.size()?ts[i].offset:0,"document nesting limit");
        struct Guard{size_t& depth;~Guard(){--depth;}} guard{depth};
        auto t=take();
        if(t.cat==Cat::begin)return form("group",seq(true,{}));
        if(t.cat==Cat::space)return Syntax::atom(" ");
        if(t.cat==Cat::math){bool display=i<ts.size()&&ts[i].cat==Cat::math;if(display)++i;auto v=seq(false,{},"$");if(display){if(i==ts.size()||ts[i].cat!=Cat::math)throw SourceError(t,"unclosed display math");++i;}return form(display?"displaymath":"math",std::move(v));}
        if(t.cat==Cat::superscript||t.cat==Cat::subscript)return form(t.cat==Cat::superscript?"sup":"sub",{arg()});
        if(t.cat==Cat::active&&t.text=="~")return Syntax::atom("\xC2\xA0");
        if(t.cat!=Cat::control&&t.cat!=Cat::active){if(t.cat==Cat::parameter)throw SourceError(t,"parameter marker outside macro");return Syntax::atom(t.text);}
        auto n=t.text;
        if(n=="("||n=="[")return form(n=="("?"math":"displaymath",seq(false,{},n=="("?")":"]"));
        if(n=="begin"){
            auto env=trim(text(arg()));
            if(declarations){
                static const std::set<std::string> grids={"array","matrix","pmatrix","bmatrix","Bmatrix","vmatrix","Vmatrix","cases","aligned","split","gathered"};
                if(grids.count(env)){
                    if(!math_depth)throw SourceError(t,"inline math alignment outside math");
                    auto spec=env=="array"?trim(text(arg())):std::string{};
                    if(env=="array"&&spec.empty())throw SourceError(t,"array needs a column specification");
                    return math_grid(env,spec,(env=="aligned"||env=="split"||env=="gathered")?"inline-display":"inline");
                }
                if(env=="align"||env=="align*"||env=="gather"||env=="gather*"){
                    if(math_depth)throw SourceError(t,"nested display alignment");
                    return form("displaymath",{math_grid(env,{},env.ends_with("*")?"unnumbered":"numbered")});
                }
                if(env=="equation"||env=="equation*"){
                    if(math_depth)throw SourceError(t,"nested equation");
                    return form(env=="equation"?"math-equation":"math-equation-star",seq(false,env));
                }
            }
            auto e=envs.find(env);if(e==envs.end())throw SourceError(t,"unsupported environment "+env);
            return form(e->second,seq(false,env));
        }

        if(n=="qtexhskip"||n=="qtexvskip"||n=="qtexkern"||n=="qtexpenalty")return form(n,{arg()});
        if(n=="qtexdrawing")return form("drawing",{drawing_field(),drawing_field(),drawing_field(),drawing_field()});
        if(n=="includesvg"){
            if(math_depth)throw SourceError(t,"includesvg is not allowed inside math");
            spaces();
            if(take().cat!=Cat::begin)throw SourceError(t,"includesvg requires a braced filename");
            std::string filename;
            while(true){
                const auto& part=take();
                if(part.cat==Cat::end)break;
                if(part.cat!=Cat::letter&&part.cat!=Cat::other&&part.cat!=Cat::space&&part.cat!=Cat::subscript)
                    throw SourceError(part,"invalid token in SVG filename");
                if(filename.size()+part.text.size()>4096)throw SourceError(t,"SVG filename limit");
                filename+=part.text;
            }
            try{return svg_drawing(graphics::import_svg(scripts.read_svg(trim(std::move(filename)),t.file)));}
            catch(const std::exception& e){throw SourceError(t,e.what());}
        }
        if(n=="qtexinsert")return form(n,{arg(),arg()});
        if(n=="hbox"||n=="vbox"){spaces();if(i==ts.size()||ts[i].cat!=Cat::begin)throw SourceError(t.offset,"natural box requires a braced list (to/spread unsupported)");return form(n,{arg()});}
        if(n=="par")return form("parbreak");
        if(n=="newpage")return form("pagebreak");
        if(n=="\\")return form("break");
        if(n==" "||n=="%"||n=="#"||n=="&"||n=="_"||n=="{"||n=="}"||n=="$")return Syntax::atom(n);
        if(n=="sqrt"){auto index=optional_math_index();auto body=arg();if(!index)return form("sqrt",{std::move(body)});return form("root",{std::move(body),std::move(*index)});}
        if(n=="left"||n=="right"){
            auto d=nonspace_delimiter();
            return form(n=="left"?"left-fence":"right-fence",{Syntax::atom(d)});
        }
        if(n=="displaystyle"||n=="textstyle"||n=="scriptstyle"||n=="scriptscriptstyle")
            return form("math-style-decl",{Syntax::atom(n.substr(0,n.size()-5))});
        if((n=="dfrac"||n=="tfrac")&&arities.contains(n))
            return form("math-style",{Syntax::atom(n=="dfrac"?"display":"text"),form("frac",{arg(),arg()})});
        if(math_depth&&(n=="hat"||n=="widehat"||n=="tilde"||n=="widetilde"||n=="vec"||n=="dot"||n=="ddot"||n=="bar"||n=="overline"||n=="underline"||n=="overbrace"||n=="underbrace"))
            return form("math-accent",{Syntax::atom(n),arg()});
        if(math_depth&&(n=="overset"||n=="underset"||n=="stackrel"))return form("math-over-under",{Syntax::atom(n),arg(),arg()});
        if(math_depth&&n=="tag")return form("math-tag",{arg()});
        if(math_depth&&(n=="notag"||n=="nonumber"))return form("math-notag");
        if(math_depth){
            static const std::map<std::string,std::string> variants={{"mathrm","normal"},{"mathbf","bold"},{"mathit","italic"},{"mathbb","double-struck"},{"mathcal","script"},{"mathfrak","fraktur"},{"mathsf","sans-serif"},{"mathtt","monospace"},{"boldsymbol","bold-italic"}};
            if(auto v=variants.find(n);v!=variants.end())return form("math-variant",{Syntax::atom(v->second),arg()});
        }
        if(n=="mathchoice")return form("math-choice",{arg(),arg(),arg(),arg()});
        if(n=="genfrac")return form("math-genfrac",{arg(),arg(),arg(),arg(),arg(),arg()});
        if(n=="dbinom"||n=="tbinom"){
            auto f=form("group",{form("left-fence",{Syntax::atom("(")}),arg(),form("atop"),arg(),form("right-fence",{Syntax::atom(")")})});
            return form("math-style",{Syntax::atom(n=="dbinom"?"display":"text"),std::move(f)});
        }
        if(n=="choose"||n=="brack"||n=="brace")return form("math-infix-"+n);
        if(n=="limits"||n=="nolimits"||n=="displaylimits")return form("math-limits",{Syntax::atom(n)});
        if(n=="mathord"||n=="mathop"||n=="mathbin"||n=="mathrel"||n=="mathopen"||n=="mathclose"||n=="mathpunct"||n=="mathinner")
            return form("math-class",{Syntax::atom(n.substr(4)),arg()});
        if(n=="operatorname")return form("math-name",{arg()});
        static const std::map<std::string,std::string> big_ops={{"sum","∑"},{"prod","∏"},{"coprod","∐"},{"int","∫"},{"oint","∮"},{"bigcup","⋃"},{"bigcap","⋂"},{"bigoplus","⨁"},{"bigotimes","⨂"}};
        if(auto op=big_ops.find(n);op!=big_ops.end())return form("math-large",{Syntax::atom(op->second)});
        static const std::set<std::string> names={"lim","limsup","liminf","sup","inf","max","min","sin","cos","tan","log","ln","exp","det","gcd"};
        if(names.count(n))return form("math-name",{Syntax::atom(n)});
        if(math_depth){
            static const std::map<std::string,std::string> spacing={{",","3"},{":","4"},{">","4"},{";","5"},{"!","-3"},{"quad","18"},{"qquad","36"},{"thinspace","3"},{"medspace","4"},{"thickspace","5"},{"negthinspace","-3"}};
            if(auto sp=spacing.find(n);sp!=spacing.end())return form("math-space",{Syntax::atom(sp->second)});
            if(n=="mkern"||n=="mskip"){
                spaces();std::string value;
                while(i<ts.size()&&ts[i].cat==Cat::other&&ts[i].text.size()==1&&std::string_view("0123456789.+-").find(ts[i].text)!=std::string_view::npos)value+=ts[i++].text;
                if(value.starts_with("+"))value.erase(0,1);
                spaces();if(i+1>=ts.size()||ts[i].text!="m"||ts[i+1].text!="u"||ts[i].cat==Cat::control||ts[i+1].cat==Cat::control)throw SourceError(t,"math kern requires a numeric mu unit");
                i+=2;spaces();
                auto word=[&](std::string_view w){if(w.size()>ts.size()-i)return false;for(size_t j=0;j<w.size();++j)if(ts[i+j].text!=w.substr(j,1)||ts[i+j].cat!=Cat::letter)return false;return true;};
                if(n=="mskip"&&(word("plus")||word("minus")))throw SourceError(t,"stretchable math glue is not supported");
                return form("math-space",{Syntax::atom(value)});
            }
        }
        if(n=="quad")return Syntax::atom("  ");
        if(n=="qquad")return Syntax::atom("    ");
        if(n=="ldots"||n=="dots")return Syntax::atom("…");
        if(declarations&&n=="numberwithin"){
            if(math_depth)throw SourceError(t,"numberwithin is not allowed inside math");
            auto counter_name=[&]{
                spaces();
                if(i==ts.size()||ts[i].cat!=Cat::begin)throw SourceError(t,"numberwithin requires braced counter names");
                auto name=arg();
                if(!std::all_of(name.children.begin(),name.children.end(),[](const auto& part){return part.kind==m::SyntaxKind::atom;}))
                    throw SourceError(t,"numberwithin requires literal counter names");
                return Syntax::atom(trim(text(name)));
            };
            return form("math-numberwithin",{counter_name(),counter_name()});
        }
        if(declarations&&(n=="documentclass"||n=="usepackage")){auto o=optional();auto value=arg();return form(n,{std::move(value),Syntax::atom(o)});}
        if(math_depth&&n=="to")n="rightarrow";

        static const std::map<std::string,std::string> symbols={{"alpha","α"},{"beta","β"},{"gamma","γ"},{"delta","δ"},{"theta","θ"},{"lambda","λ"},{"pi","π"},{"sigma","σ"},{"omega","ω"},{"infty","∞"},{"times","×"},{"cdot","·"},{"le","≤"},{"ge","≥"},{"neq","≠"},{"pm","±"},{"rightarrow","→"},{"sum","∑"},{"int","∫"},{"forall","∀"},{"exists","∃"},{"nexists","∄"},{"neg","¬"},{"land","∧"},{"lor","∨"},{"wedge","∧"},{"vee","∨"},{"implies","⇒"},{"iff","⇔"},{"leftrightarrow","↔"},{"Rightarrow","⇒"},{"Leftarrow","⇐"},{"Leftrightarrow","⇔"},{"leftarrow","←"},{"mapsto","↦"},{"in","∈"},{"notin","∉"},{"subset","⊂"},{"subseteq","⊆"},{"supset","⊃"},{"supseteq","⊇"},{"cup","∪"},{"cap","∩"},{"setminus","∖"},{"emptyset","∅"},{"equiv","≡"},{"approx","≈"},{"sim","∼"},{"propto","∝"},{"leq","≤"},{"geq","≥"},{"ne","≠"},{"partial","∂"},{"nabla","∇"},{"epsilon","ε"},{"varepsilon","ϵ"},{"phi","φ"},{"varphi","ϕ"},{"rho","ρ"},{"varrho","ϱ"},{"psi","ψ"},{"chi","χ"},{"tau","τ"},{"mu","μ"},{"nu","ν"},{"xi","ξ"},{"eta","η"},{"zeta","ζ"},{"kappa","κ"},{"upsilon","υ"},{"Gamma","Γ"},{"Delta","Δ"},{"Theta","Θ"},{"Lambda","Λ"},{"Pi","Π"},{"Sigma","Σ"},{"Phi","Φ"},{"Psi","Ψ"},{"Omega","Ω"},{"Xi","Ξ"},{"langle","⟨"},{"rangle","⟩"},{"lbrace","{"},{"rbrace","}"},{"vert","|"},{"Vert","‖"}};
        if(auto p=symbols.find(n);p!=symbols.end())return Syntax::atom(p->second);
        bool extension=false;size_t arity=0;
        if(auto p=arities.find(n);p!=arities.end())arity=p->second;
        else if(auto p=ext.find(n);p!=ext.end()){arity=p->second;extension=true;}
        else {
            SourceError e(t,"undefined or unsupported command \\"+n);
            for(const auto& [name,arity]:arities){(void)arity;e.alternatives.push_back(name);}
            for(const auto& [name,arity]:ext){(void)arity;e.alternatives.push_back(name);}
            throw e;
        }
        m::SyntaxList args;for(size_t j=0;j<arity;++j)args.push_back(arg());
        return extension?m::make_ast_extension(n,std::move(args)):form(n,std::move(args));
    }
};
DocumentNode lower(const Syntax& s,const std::string& file,const OriginMap* origins=nullptr){
    (void)file;
    f::Span span{};
    if(origins){auto found=origins->find({s.kind,s.text});if(found!=origins->end()&&found->second)span=*found->second;}
    f::Tags tags{{"source-provenance",span.file.empty()?"unknown":"original"}};

    if(s.kind==m::SyntaxKind::atom)return {"text",s.text,{},std::move(span),std::move(tags)};
    if(s.kind!=m::SyntaxKind::form)throw std::runtime_error("unexpanded syntax object: "+s.text);
    if(s.text=="qtexhskip"||s.text=="qtexvskip"||s.text=="qtexkern"||s.text=="qtexpenalty"){
        DocumentNode node(s.text,{}, {},span,tags);node.tags["value"]=text(s.children.at(0));return node;
    }
    if(s.text=="drawing"){
        constexpr std::array fields{"width","height","depth"};
        if(s.children.size()!=4)throw std::invalid_argument("invalid inline drawing record");
        for(size_t i=0;i<fields.size();++i)tags[fields[i]]=text(s.children[i]);
        DocumentNode node("drawing",text(s.children[3]),{},std::move(span),std::move(tags));
        (void)drawing_from_node(node);
        return node;
    }
    if(s.text=="qtexinsert"){
        DocumentNode node("footnote",{}, {},span,tags);node.tags["insertion-class"]=text(s.children.at(0));node.children.push_back(lower(s.children.at(1),file,origins));return node;
    }
    std::vector<DocumentNode> c;for(auto&x:s.children)c.push_back(lower(x,file,origins));
    return {s.text,{},std::move(c),std::move(span),std::move(tags)};
}
std::string content(const DocumentNode& n){if(n.kind=="text"||(n.kind=="ref"&&n.children.empty()))return n.text;std::string s;for(auto& c:n.children)s+=content(c);return s;}
bool has_drawing(const DocumentNode& n){
    return n.kind=="drawing" || std::any_of(n.children.begin(),n.children.end(),has_drawing);
}
void flatten_groups(std::vector<DocumentNode>& dst,DocumentNode n){
    if(n.kind=="group"){for(auto& c:n.children)flatten_groups(dst,std::move(c));}
    else dst.push_back(std::move(n));
}
bool block(std::string_view k){return k=="h1"||k=="h2"||k=="h3"||k=="ul"||k=="ol"||k=="blockquote"||k=="center"||k=="displaymath"||k=="pagebreak"||k=="titleblock"||k=="toc"||k=="qtexvskip"||k=="vbox";}
void paragraphs(DocumentNode& n){
    if(n.kind=="ul"||n.kind=="ol"){
        std::vector<DocumentNode> raw;for(auto& c:n.children)flatten_groups(raw,std::move(c));n.children.clear();DocumentNode* item=nullptr;
        for(auto& c:raw){if(c.kind=="item-marker"){n.children.emplace_back("li");item=&n.children.back();}else if(item)item->children.push_back(std::move(c));else if(!trim(content(c)).empty()||has_drawing(c))throw std::runtime_error("list content before first item");}
        for(auto& c:n.children)paragraphs(c);
        return;
    }
    if(n.kind!="document"&&n.kind!="blockquote"&&n.kind!="center"&&n.kind!="li"){for(auto& c:n.children)paragraphs(c);
        return;}
    std::vector<DocumentNode> raw;for(auto& c:n.children)flatten_groups(raw,std::move(c));n.children.clear();DocumentNode p("p");
    auto flush=[&]{if(!trim(content(p)).empty()||has_drawing(p)||std::any_of(p.children.begin(),p.children.end(),[](auto&x){return x.kind=="label"||x.kind=="ref"||x.kind=="qtexhskip"||x.kind=="qtexkern"||x.kind=="qtexpenalty"||x.kind=="hbox"||x.kind=="footnote";}))n.children.push_back(std::move(p));p=DocumentNode("p");};
    for(auto& c:raw){if(c.kind=="parbreak"){flush();}else if(block(c.kind)){flush();paragraphs(c);n.children.push_back(std::move(c));}else{if(c.kind=="text"&&p.children.empty()){auto first=c.text.find_first_not_of(" \r\n\t");c.text=first==c.text.npos?std::string{}:c.text.substr(first);}p.children.push_back(std::move(c));}}flush();
}
void metadata(Document& d,DocumentNode& n,std::string& options,std::vector<std::string>& requested){
    std::vector<DocumentNode> next;
    for(auto& c:n.children){
        if(c.kind=="title"||c.kind=="author"||c.kind=="date"||c.kind=="language"){
            auto v=trim(content(c));if(c.kind=="title")d.title=v;else if(c.kind=="author")d.author=v;else if(c.kind=="language")d.language=v;
        }else if(c.kind=="documentclass"){
            d.class_name=trim(content(c.children.at(0)));options=content(c.children.at(1));
        }else if(c.kind=="usepackage"){
            std::stringstream s(content(c.children.at(0)));std::string p;while(std::getline(s,p,','))requested.push_back(trim(p));
        }else if(c.kind=="group"){metadata(d,c,options,requested);next.push_back(std::move(c));}
        else next.push_back(std::move(c));
    }n.children=std::move(next);
}
void resolve(Document& d){ detail::resolve_extensions(d); }
f::Contract document_contract(){
    f::Contract c;for(auto k:{"document","group","p","strong","em","mono","underline","h1","h2","h3","ul","ol","li","blockquote","center","math","displaymath","sup","sub","sqrt","titleblock","toc","href","url","footnote","cite"})c[k]={};
    for(auto k:{"text","label","ref","tocentry","break","pagebreak","parbreak","item-marker","drawing"})c[k]={0,0};
    for(auto k:{"qtexhskip","qtexvskip","qtexkern","qtexpenalty"})c[k]={0,0};
    c["hbox"]={1,1};c["vbox"]={1,1};
    c["math-table"]={3,258};c["math-row"]={1,64};c["math-equation"]={};c["math-equation-star"]={};c["math-tag"]={1,1};c["math-notag"]={0,0};c["math-over-under"]={3,3};c["math-variant"]={2,2};c["math-accent"]={2,2};c["math-genfrac"]={6,6};for(auto name:{"math-infix-choose","math-infix-brack","math-infix-brace"})c[name]={0,0};c["math-space"]={1,1};c["math-style-decl"]={1,1};c["math-style"]={2,2};c["math-choice"]={4,4};c["math-class"]={2,2};c["math-limits"]={1,1};c["math-name"]={1,1};c["math-large"]={1,1};c["frac"]={2,2};c["root"]={2,2};c["left-fence"]={1,1};c["right-fence"]={1,1};c["mathtext"]={1,1};c["over"]={0,0};c["atop"]={0,0};c["href"]={2,2};
    for(auto k:{"url","sqrt","sup","sub","strong","em","mono","underline"})c[k]={1,1};
    return c;
}
std::string scripts(std::string source,const std::map<std::string,Compiler::Script>& registered){
    // Explicit script commands are recognized before TeX tokenization. No
    // evaluator is installed by default. Comments and escaped braces are skipped.
    std::string out;size_t pos=0;
    while(pos<source.size()){
        size_t start=pos;
        if(source[pos]=='%'){auto end=source.find('\n',pos);if(end==source.npos)end=source.size();out+=source.substr(pos,end-pos);pos=end;continue;}
        if(source[pos]!='\\'){out+=source[pos++];continue;}
        ++pos;
        if(pos==source.size()){out+='\\';break;}
        if(!std::isalpha(static_cast<unsigned char>(source[pos]))){out+=source.substr(start,2);++pos;continue;}
        while(pos<source.size()&&std::isalpha(static_cast<unsigned char>(source[pos])))++pos;
        auto name=source.substr(start+1,pos-start-1);
        auto cb=registered.find(name);
        if(cb==registered.end()){out+=source.substr(start,pos-start);continue;}
        while(pos<source.size()&&std::isspace(static_cast<unsigned char>(source[pos])))++pos;
        if(pos==source.size()||source[pos++]!='{')throw SourceError(start,"script requires braced source");
        size_t begin=pos,depth=1;char quote=0;while(pos<source.size()&&depth){char ch=source[pos++];if(quote){if(ch=='\\'&&pos<source.size())++pos;else if(ch==quote)quote=0;}else if(ch=='\''||ch=='"')quote=ch;else if(ch=='{')++depth;else if(ch=='}')--depth;}
        if(depth)throw SourceError(start,"unterminated script");
        out+=cb->second(std::string_view(source).substr(begin,pos-begin-1));if(out.size()>8*1024*1024)throw SourceError(start,"script output limit");
    }return out;
}
std::string load_format(std::string name, ScriptJob& scripts) {
    namespace fs = std::filesystem;
    fs::path file(std::move(name));
    if (!file.has_extension()) file += ".fmt";
    std::vector<fs::path> paths{fs::current_path()};
    if (!file.has_parent_path()) {
        if (const auto* search = std::getenv("TEXFORMATS")) {
            std::istringstream list(search);
            for (std::string dir; std::getline(list, dir, ':');)
                if (!dir.empty()) paths.emplace_back(dir);
        }
    }
    for (const auto& dir : paths) {
        auto path = dir / file;
        if (!fs::is_regular_file(path)) continue;
        return scripts.read_format(path);
    }
    throw std::runtime_error("cannot find Quoinstone format " + file.string());
}
}
graphics::Drawing drawing_from_node(const DocumentNode& node) {
    if (node.kind!="drawing" || !node.children.empty()) throw std::invalid_argument("invalid inline drawing node");
    auto dimension=[&](const char* name) {
        const auto i=node.tags.find(name);
        if (i==node.tags.end()) throw std::invalid_argument(std::string("missing drawing ")+name);
        const auto& text=i->second;
        texlayout::Sp value;
        const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
        if (result.ec!=std::errc{} || result.ptr!=text.data()+text.size() || value<0 || value>texlayout::max_dimen)
            throw std::invalid_argument(std::string("invalid drawing ")+name);
        return texlayout::bp(value);
    };
    graphics::Drawing drawing{dimension("width"),dimension("height"),dimension("depth"),{}};
    DrawingSource(node.text).read(drawing);
    drawing.validate();
    return drawing;
}
Compiler::Compiler():contract_(document_contract()){
    register_class("plain",m::MetaClass(Syntax::identifier("plain"),{{Syntax::identifier("fontsize"),Syntax::atom("11")},{Syntax::identifier("papersize"),Syntax::atom("letter")}}));
    for(auto [name,node]:std::map<std::string,std::string>{{"frac","frac"},{"sqrt","sqrt"},{"text","mathtext"},{"over","over"},{"atop","atop"}}){
        arities_[name]=name=="frac"?2:(name=="over"||name=="atop")?0:1;
        if(name!=node)define_node(name,node,arities_[name]);
    }
}
void Compiler::define_node(std::string n,std::string node,size_t arity){
    if(n==node){if(!safe_name(n)||arity>32)throw std::invalid_argument("invalid semantic command");arities_[n]=arity;return;}
    define(std::move(n),arity,[node=std::move(node)](const Syntax& s,m::ExpansionContext&)->std::optional<Syntax>{return form(node,s.children);});
}
void Compiler::register_environment(std::string name,std::string node){if(!safe_name(name)||!safe_name(node))throw std::invalid_argument("invalid environment");environments_[std::move(name)]=std::move(node);}
void Compiler::set_default_class(std::string name){if(!classes_.count(name))throw std::invalid_argument("unknown default class");default_class_=std::move(name);}
void Compiler::define(std::string n,size_t arity,m::Macro macro){if(!safe_name(n)||arity>32)throw std::invalid_argument("invalid structural macro");macros_.define(n,std::move(macro));arities_[n]=arity;}
void Compiler::define_extension(std::string n,size_t arity,m::Macro macro){if(!safe_name(n)||arity>32)throw std::invalid_argument("invalid AST extension");extensions_.define(n,std::move(macro));extension_arities_[n]=arity;}
void Compiler::add_transform(Transform t){if(!t)throw std::invalid_argument("empty source transform");transforms_.push_back(std::move(t));}
void Compiler::register_script(std::string name,Script s){if(!safe_name(name)||!s)throw std::invalid_argument("invalid script");scripts_[std::move(name)]=std::move(s);}
void Compiler::register_document_script(std::string name,DocumentScript script) {
    if(!safe_name(name)||!script)throw std::invalid_argument("invalid document script");
    document_scripts_[std::move(name)]=std::move(script);
}
void Compiler::register_package(std::string name,Package p){if(!safe_name(name)||!p)throw std::invalid_argument("invalid package");packages_[std::move(name)]=std::move(p);}
void Compiler::register_class(std::string name,m::MetaClass schema){if(!safe_name(name))throw std::invalid_argument("invalid document class");classes_.insert_or_assign(std::move(name),std::move(schema));}
std::string Compiler::prepare_source(std::string_view source) const {
    if(source.size()>8*1024*1024)throw SourceError(0,"source limit exceeded");
    std::string prepared(source);
    for (const auto& transform : transforms_) {
        prepared=transform(prepared);
        if(prepared.size()>8*1024*1024)throw SourceError(0,"source transform limit exceeded");
    }
    return scripts(std::move(prepared),scripts_);
}
Document Compiler::parse(std::string_view source,std::string file){
    return parse_document(source,std::move(file),{});
}
Document Compiler::parse_document(std::string_view source,std::string file,const Options& options,std::string* dump,Result* tracking){
    // Per-document copy prevents package definitions from leaking into later documents.
    Compiler session=*this;
    Result local;
    if(!tracking)tracking=&local;
    auto source_id=file.empty()||file=="-"?std::string("<memory>"):std::filesystem::weakly_canonical(file).string();
    // In script-only format jobs the CLI supplies no TeX source. The host
    // selected script is a separate resource, not the empty TeX snapshot.
    if(source.empty()&&!options.format_script.empty()&&
       std::filesystem::weakly_canonical(options.format_script).string()==source_id)source_id="<memory>";
    tracking->sources.add(source_id,std::string(source));
    ScriptJob scripts(session.document_scripts_,file,session.format_declarations_,options.texlib,options.resource_policy,tracking);
    auto format = options.tex_format;
    if (!dump && format.empty())
        if (const auto* configured = std::getenv("QUOINTEX_FORMAT")) format = configured;
    if (dump && !format.empty()) throw std::invalid_argument("a format dump starts with fresh state");
    // Restore action indices before queuing any commands from the new document.
    auto format_bytes = format.empty() ? std::string{} : load_format(format,scripts);
    std::optional<format_io::Reader> snapshot;
    if (!format.empty()) {
        snapshot.emplace(format_bytes);
        scripts.load(*snapshot);
    }
    auto prepared=scripts.prepare(session.prepare_source(source),options.format_script);
    auto machine=[&]{
        try{return TokenMachine(prepared);}
        catch(SourceError& e){
            if(prepared==source&&e.offset<source.size()){e.file=source_id;e.original=true;e.end=e.offset+1;}
            throw;
        }
    }();
    machine.source_identity(source_id,prepared==source,[&](std::string_view name,std::string_view text){
        auto id=std::string(name);return tracking->sources.contains(id)&&tracking->sources.file(id).text()==text;
    },options.resource_policy.max_include_depth);
    if (snapshot) {
        machine.load(*snapshot);
        if (!snapshot->done()) format_io::invalid();
    }
    TokenMachine::Script run_script;
    {
        ScriptBindings bindings;
        bindings.get_count=[&](unsigned index){return std::to_string(machine.get_count(index));};
        bindings.set_count=[&](unsigned index,int value){machine.set_count(index,value);};
        bindings.expand=[&](std::string_view text){return machine.expand_script_tokens(text);};
        bindings.define_macro=[&](const std::string& name,unsigned arity,std::string_view text){
            machine.define_script_macro(name,arity,text);
        };
        bindings.register_package=[&](const std::string& name){
            session.packages_.try_emplace(name,[](Compiler&){});
        };
        if (session.format_declarations_)
            bindings.register_class=[&](const std::string& name,const std::string& size,const std::string& paper){
                session.register_class(name,m::MetaClass(Syntax::identifier(name),{
                    {Syntax::identifier("fontsize"),Syntax::atom(size)},
                    {Syntax::identifier("papersize"),Syntax::atom(paper)}}));
            };
        run_script=[&,bindings=std::move(bindings)](std::size_t id,TokenMachine&){return scripts.execute(id,bindings);};
    }
    auto tokens=machine.run(run_script, [&](std::string_view name, std::string_view parent) {
        return scripts.input(name, parent);
    }, plain_tex_, dump != nullptr);
    if (dump) {
        format_io::Writer writer;
        writer.raw(format_io::magic);
        scripts.dump(writer);
        machine.dump(writer);
        *dump = std::move(writer.bytes);
        return {};
    }
    // Locate explicit package declarations before parsing structural commands.
    std::set<std::string> loaded;
    std::vector<std::string> declared_packages;
    for(size_t i=0;i<tokens.size();++i)if(session.format_declarations_&&tokens[i].cat==Cat::control&&tokens[i].text=="usepackage"){
        size_t j=i+1;while(j<tokens.size()&&tokens[j].cat==Cat::space)++j;
        if(j<tokens.size()&&tokens[j].text=="[")throw SourceError(tokens[j].offset,"package options are not supported");
        while(j<tokens.size()&&tokens[j].cat==Cat::space)++j;
        if(j==tokens.size()||tokens[j++].cat!=Cat::begin)throw SourceError(tokens[i].offset,"usepackage needs a group");
        std::string names;while(j<tokens.size()&&tokens[j].cat!=Cat::end)names+=tokens[j++].text;
        if(j==tokens.size())throw SourceError(tokens[i].offset,"unterminated package");
        std::stringstream ss(names);std::string name;while(std::getline(ss,name,',')){name=trim(name);declared_packages.push_back(name);}
    }
    session.load_packages(declared_packages,loaded);
    Reader reader{tokens,session.arities_,session.extension_arities_,session.environments_,session.format_declarations_,scripts};
    auto tree=form("document",reader.seq(false,{}));
    const auto original_tree=tree;
    m::ExpansionLimits lim{50000,256,500000};
    tree=m::expand_stages(session.macros_,tree,{0},lim);
    tree=session.extensions_.expand(tree,0,lim);
    tree=session.macros_.expand(tree,0,lim);
    tree=session.ppx_.run(std::move(tree),1);
    auto rewritten=session.rewriter_.run(std::move(tree));if(rewritten.stop!=firestone::rewrite::RewriteStop::NormalForm)throw std::runtime_error("document rewrite budget exceeded");
    if(rewritten.syntax==original_tree){
        std::set<OriginKey> seen;
        std::vector<const Syntax*> todo{&rewritten.syntax};
        while(!todo.empty()){auto node=todo.back();todo.pop_back();OriginKey key{node->kind,node->text};
            if(!seen.insert(key).second)reader.origins[key].reset();
            for(auto& child:node->children)todo.push_back(&child);
        }
    }
    Document d;d.class_name=session.default_class_;d.root=lower(rewritten.syntax,file,rewritten.syntax==original_tree?&reader.origins:nullptr);
    if(d.root.kind!="document")throw std::runtime_error("document root required");
    std::string class_options;std::vector<std::string> requested;metadata(d,d.root,class_options,requested);
    auto clazz=session.classes_.find(d.class_name);if(clazz==session.classes_.end())throw std::runtime_error("unknown document class: "+d.class_name);
    m::Protocol publishable(Syntax::identifier("layout"),{Syntax::identifier("fontsize"),Syntax::identifier("papersize")});
    if(!publishable.matches(clazz->second))throw std::runtime_error("document class does not satisfy layout protocol");
    std::vector<m::MetaBinding> values;std::stringstream os(class_options);std::string setting;while(std::getline(os,setting,',')){setting=trim(setting);if(setting=="10pt"||setting=="11pt"||setting=="12pt")values.emplace_back(Syntax::identifier("fontsize"),Syntax::atom(setting.substr(0,2)));else if(setting=="a4paper"||setting=="letterpaper")values.emplace_back(Syntax::identifier("papersize"),Syntax::atom(setting=="a4paper"?"a4":"letter"));else if(!setting.empty())throw std::runtime_error("unsupported document class option: "+setting);}
    m::MetaObject obj(clazz->second,std::move(values));auto fs=obj.find(Syntax::identifier("fontsize"));auto ps=obj.find(Syntax::identifier("papersize"));
    const auto& font_size=scripts.font_size().empty()?fs->text:scripts.font_size();
    std::size_t parsed=0;
    d.font_size=std::stod(font_size,&parsed);
    if(parsed!=font_size.size()||!(d.font_size>=6&&d.font_size<=72))throw std::runtime_error("invalid class font size");
    const auto& paper_size=scripts.paper_size().empty()?ps->text:scripts.paper_size();
    if(paper_size!="a4"&&paper_size!="letter")throw std::runtime_error("invalid class paper size");
    d.a4=paper_size=="a4";
    if(!safe_name(d.language))throw std::runtime_error("invalid document language");
    auto root=d.dependencies.add_node(source_id);for(auto& p:loaded){auto id=d.dependencies.add_node("package:"+p);d.dependencies.add_edge(root,id);}
    std::map<std::string,firestone::ir::NodeId> nodes;
    for(auto id:d.dependencies.nodes())nodes.emplace(d.dependencies.node(id),id);
    auto node=[&](const std::string& name){auto found=nodes.find(name);if(found!=nodes.end())return found->second;
        auto id=d.dependencies.add_node(name);nodes.emplace(name,id);return id;};
    for(const auto& edge:tracking->include_edges){auto from=node(edge.first),to=node(edge.second);d.dependencies.add_edge(from,to);}
    session.link_manifest_dependencies(d);
    resolve(d);paragraphs(d.root);
    auto errors=f::verify_ast(d.root,session.contract_);if(!errors.empty())throw std::runtime_error("document contract: "+errors.front().message);
    (void)math_formulas(d.root);
    return d;
}
Result Compiler::compile(std::string_view source,const Options& opts,std::string file){
    Result r;
    try {
        if (opts.format==Format::tex_format) {
            parse_document(source,file,opts,&r.bytes,&r);
            return r;
        }
        r.document=parse_document(source,file,opts,nullptr,&r);
        if(r.document.language=="en"&&opts.language!="en")r.document.language=opts.language;
        if(opts.numeral_policy!=orient::NumeralPolicy::preserve){
            auto localize=[&](auto&& self,DocumentNode& node)->void{
                // Preserve mathematical notation, URLs, source code and drawing data.
                if(node.kind=="math"||node.kind=="displaymath"||node.kind=="mono"||
                   node.kind=="verbatim"||node.kind=="code"||node.kind=="url"||
                   node.kind=="href"||node.kind=="drawing")return;
                if(node.kind=="text")node.text=orient::numerals(node.text,opts.numeral_policy);
                for(auto& child:node.children)self(self,child);
            };
            localize(localize,r.document.root);
        }
        if(!safe_name(r.document.language))throw std::runtime_error("invalid document language");
        if (!plain_tex_ || !r.document.root.children.empty() ||
            (opts.format!=Format::pdf && opts.format!=Format::postscript && opts.format!=Format::dvi))
            r.bytes=render(r.document,opts,&r.pages);
    } catch (const SourceError& e) {
        namespace diag=firestone::diag;
        r.error=(e.file.empty()?(file.empty()?"input":file):e.file)+":"+std::to_string(e.offset)+": "+e.what();
        diag::Diagnostic d("QUOIN_SOURCE",diag::Severity::Error,e.what());
        if(e.original && !e.file.empty()){
            diag::SourceSpan span{e.file,e.offset,e.end};
            if(r.sources.valid(span)){
                d.primary=span;
                auto spelling=r.sources.slice(span);
                if(spelling.starts_with("\\") && !e.alternatives.empty()){
                    std::vector<std::pair<std::size_t,std::string>> ranked;
                    for(const auto& candidate:e.alternatives){
                        auto distance=firestone::repair::edit_distance(spelling.substr(1),candidate,4096);
                        if(distance.distance&&*distance.distance>0&&*distance.distance<=2)
                            ranked.emplace_back(*distance.distance,candidate);
                    }
                    std::sort(ranked.begin(),ranked.end());
                    ranked.erase(std::unique(ranked.begin(),ranked.end()),ranked.end());
                    for(std::size_t i=0;i<ranked.size()&&i<3;++i){
                        auto fix=diag::fix("Possible command typo",{diag::make_edit(r.sources,span,"\\"+ranked[i].second)},diag::Applicability::MaybeIncorrect);
                        if(diag::preview_fix(r.sources,fix))d.fix(std::move(fix));
                    }
                }
            }
        }
        if(!d.primary)d.info(diag::info("Original byte mapping unavailable for this diagnostic; no automatic fix."));
        for(const auto& edge:r.include_edges)d.origin({"resource",diag::info(edge.first+" -> "+edge.second)});
        r.diagnostics.push_back(std::move(d));
    } catch (const std::exception& e) {
        r.error=(file.empty()?"input":file)+": "+e.what();
        r.diagnostics.emplace_back("QUOIN_COMPILE",firestone::diag::Severity::Error,e.what());
        for(const auto& edge:r.include_edges)r.diagnostics.back().origin({"resource",firestone::diag::info(edge.first+" -> "+edge.second)});
    }
    if(opts.diagnostic_sink)for(const auto& d:r.diagnostics)try{opts.diagnostic_sink(d);}catch(...){}
    return r;
}
void write_atomic(const std::string& path,std::string_view bytes){
    namespace fs=std::filesystem;
    if(path.empty())throw std::invalid_argument("empty output path");
    std::string temp=path+".tmp.XXXXXX";std::vector<char> name(temp.begin(),temp.end());name.push_back(0);
    int fd=mkstemp(name.data());if(fd<0)throw std::runtime_error("cannot create output: "+std::string(std::strerror(errno)));
    try{size_t at=0;while(at<bytes.size()){auto n=::write(fd,bytes.data()+at,std::min<size_t>(bytes.size()-at,1<<20));if(n<0&&errno==EINTR)continue;if(n<=0)throw std::runtime_error("output write failed");at+=size_t(n);}
        if(::close(fd)<0){fd=-1;throw std::runtime_error("output close failed");}fd=-1;fs::rename(name.data(),path);
    }catch(...){if(fd>=0)::close(fd);::unlink(name.data());throw;}
}
}
