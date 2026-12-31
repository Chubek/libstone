#include <quoinstone/document.hpp>
#include <quoinstone/math.hpp>
#include "typography.hpp"
#include "math_font_provider.hpp"
#include "tex_layout.hpp"
#include "press_layout.hpp"
#include <charconv>
#include <postscript/dvi.hpp>
#include <mulib-utf8.h>
#include <utf8proc.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <tuple>
#include "../layout/smt_line_break.h"

namespace quoinstone::document {
namespace {
struct Style {bool bold=false,italic=false,under=false;double size=11;bool mono=false;bool operator==(const Style&o)const{return bold==o.bold&&italic==o.italic&&under==o.under&&size==o.size&&mono==o.mono;}};
namespace qm=postscript::math;
struct Span {size_t a,b;Style style;std::shared_ptr<qm::Formula> math={};std::optional<texlayout::Glue> glue={};bool kern=false;std::shared_ptr<const graphics::Drawing> drawing={};};
struct Block;
struct Footnote {size_t at;std::shared_ptr<Block> block;};
struct Block {std::string text;std::vector<Span> spans;double before=0,after=5,indent=0;bool center=false,page=false,heading=false,keep=false;
    std::vector<std::pair<size_t,size_t>> fixed;std::map<size_t,int> penalties;std::vector<Footnote> notes;
    std::optional<texlayout::Glue> vertical;std::string role="P";
};
long long integer_tag(std::string_view text){long long n=0;auto r=std::from_chars(text.data(),text.data()+text.size(),n);if(r.ec!=std::errc{}||r.ptr!=text.data()+text.size())throw std::runtime_error("invalid layout integer");return n;}
texlayout::Glue glue_tag(const DocumentNode& n){std::string_view text=n.tags.at("value");std::array<long long,5> fields{};for(size_t i=0;i<fields.size();++i){auto at=text.find(',');if((i+1==fields.size())!=(at==text.npos))throw std::runtime_error("invalid glue record");fields[i]=integer_tag(text.substr(0,at));if(at!=text.npos)text.remove_prefix(at+1);}for(unsigned i=0;i<3;++i)texlayout::checked(fields[i]);if(fields[1]<0||fields[2]<0||fields[3]<0||fields[3]>3||fields[4]<0||fields[4]>3)throw std::runtime_error("invalid glue flexibility");return {fields[0],fields[1],fields[2],unsigned(fields[3]),unsigned(fields[4])};}
bool fixed_at(const Block& b,size_t at){for(auto [a,z]:b.fixed)if(a<=at&&at<z)return true;return false;}
void append(Block& b,std::string_view s,Style style){
    if(s.empty())return;
    if(!b.spans.empty()&&!b.spans.back().math&&!b.spans.back().glue&&!b.spans.back().drawing&&b.spans.back().style==style)b.spans.back().b+=s.size();
    else b.spans.push_back({b.text.size(),b.text.size()+s.size(),style});
    b.text+=s;
}
void inline_text(Block& b,const DocumentNode& n,Style style,size_t* note_counter=nullptr){
    auto k=n.kind;
    if(k=="text"||k=="ref"||k=="tocentry"){append(b,n.text,style);return;}
    if(k=="label")return;
    if(k=="break"||k=="parbreak"){append(b,"\n",style);return;}
    if(k=="qtexhskip"||k=="qtexkern"){auto a=b.text.size();b.text+="\xEF\xBF\xBC";b.spans.push_back({a,b.text.size(),style,{},glue_tag(n),k=="qtexkern"});return;}
    if(k=="drawing"){
        const auto start=b.text.size();
        b.text+="\xEF\xBF\xBC";
        Span span{start,b.text.size(),style};
        span.drawing=std::make_shared<graphics::Drawing>(drawing_from_node(n));
        b.spans.push_back(std::move(span));
        return;
    }
    if(k=="qtexpenalty"){auto value=integer_tag(n.tags.at("value"));b.penalties[b.text.size()]=int(std::clamp(value,-10000LL,10000LL));return;}
    if(k=="hbox"){auto a=b.text.size();for(auto&c:n.children)inline_text(b,c,style,note_counter);if(b.text.find('\n',a)!=std::string::npos)throw std::runtime_error("paragraph break in horizontal box");b.fixed.push_back({a,b.text.size()});return;}
    if(k=="footnote"&&note_counter){auto number=++*note_counter;auto a=b.text.size();auto mark="["+std::to_string(number)+"]";auto st=style;st.size=std::max(6.0,style.size*.75);append(b,mark,st);b.fixed.push_back({a,b.text.size()});auto note=std::make_shared<Block>();note->role="Note";append(*note,mark+" ",st);for(auto&c:n.children)inline_text(*note,c,st,nullptr);b.notes.push_back({a,note});return;}
    if(k=="strong")style.bold=true;
    if(k=="em")style.italic=true;
    if(k=="underline")style.under=true;
    if(k=="mono")style.mono=true;
    if(k=="math"||k=="displaymath"){
        auto formula=std::make_shared<qm::Formula>(math_formula(n));
        size_t a=b.text.size();b.text+="\xEF\xBF\xBC";
        b.spans.push_back({a,b.text.size(),style,std::move(formula)});return;
    }
    if(k=="frac"&&n.children.size()==2){append(b,"(",style);inline_text(b,n.children[0],style,note_counter);append(b,")/",style);append(b,"(",style);inline_text(b,n.children[1],style,note_counter);append(b,")",style);return;}
    if(k=="sqrt")append(b,"√(",style);
    if(k=="sup")append(b,"^",style);
    if(k=="sub")append(b,"_",style);
    if(k=="footnote")append(b," (",style);
    if(k=="cite")append(b,"[",style);
    if(k=="href"&&n.children.size()==2){style.under=true;inline_text(b,n.children[1],style,note_counter);return;}
    for(auto& c:n.children)inline_text(b,c,style,note_counter);
    if(k=="sqrt"||k=="footnote")append(b,")",style);
    if(k=="cite")append(b,"]",style);
}
void blocks(std::vector<Block>& out,const DocumentNode& n,double size,size_t& note_counter,double indent=0,bool center=false,std::string role="P"){
    auto k=n.kind;
    if(k=="qtexvskip"){Block b;b.before=b.after=0;b.vertical=glue_tag(n);out.push_back(std::move(b));return;}
    if(k=="pagebreak"){Block b;b.page=true;out.push_back(std::move(b));return;}
    if(k=="ul"||k=="ol"){
        unsigned number=0;for(auto&item:n.children){size_t start=out.size();blocks(out,item,size,note_counter,indent+16,center,"LI");if(out.size()>start){auto& b=out[start];Block prefix;prefix.indent=b.indent;prefix.before=b.before;prefix.after=b.after;prefix.center=b.center;prefix.heading=b.heading;prefix.keep=b.keep;prefix.role=b.role;append(prefix,k=="ul"?"• ":std::to_string(++number)+". ",Style{false,false,false,size});auto shift=prefix.text.size();prefix.text+=b.text;for(auto s:b.spans){s.a+=shift;s.b+=shift;prefix.spans.push_back(s);}for(auto [a,z]:b.fixed)prefix.fixed.emplace_back(a+shift,z+shift);for(auto [at,p]:b.penalties)prefix.penalties[at+shift]=p;for(auto note:b.notes){note.at+=shift;prefix.notes.push_back(std::move(note));}b=std::move(prefix);}}return;
    }
    if(k=="toc"){Block title;title.heading=true;title.before=8;append(title,"Contents",Style{true,false,false,size*1.35});out.push_back(std::move(title));for(auto& e:n.children){Block b;b.indent=indent+8;append(b,e.tags.at("number")+" "+e.text,Style{false,false,false,size});out.push_back(std::move(b));}return;}
    if(k=="document"||k=="group"||k=="li"||k=="blockquote"||k=="center"||k=="titleblock"){
        for(auto& c:n.children)blocks(out,c,size,note_counter,indent+(k=="blockquote"?24:0),center||k=="center"||k=="titleblock",k=="blockquote"?"BlockQuote":role);
        return;
    }
    Block b;b.indent=indent;b.center=center||k=="displaymath";b.keep=k=="vbox";b.role=k=="displaymath"?"Formula":role;Style s{false,false,false,size};
    if(k=="h1"||k=="h2"||k=="h3"){b.heading=true;b.role=k=="h1"?"H1":k=="h2"?"H2":"H3";b.before=12;b.after=7;s.bold=true;s.size*=k=="h1"?1.5:k=="h2"?1.3:1.15;if(auto i=n.tags.find("number");i!=n.tags.end())append(b,i->second+" ",s);}
    inline_text(b,n,s,&note_counter);if(!b.text.empty()||!b.penalties.empty())out.push_back(std::move(b));
}
std::string default_font(bool bold,bool italic,bool mono=false){
    const std::string family=mono?"LiberationMono":"LiberationSans";
    const std::string style=bold?(italic?"BoldItalic":"Bold"):(italic?"Italic":"Regular");
    if (const auto data=postscript::bundled_texlib(); !data.empty()) {
        const auto asset=data/"semantic-fonts"/(family+"-"+style+".ttf");
        if (std::filesystem::is_regular_file(asset)) return asset.string();
    }
    std::string file=bold?(italic?"DejaVuSans-BoldOblique.ttf":"DejaVuSans-Bold.ttf"):(italic?"DejaVuSans-Oblique.ttf":"DejaVuSans.ttf");
    if(mono)file.insert(10,"Mono");
    for(auto base:{"/usr/share/fonts/truetype/dejavu/","/usr/share/fonts/TTF/","/usr/local/share/fonts/"}){std::string p=std::string(base)+file;if(std::filesystem::is_regular_file(p))return p;}
    for(auto base:{"/usr/share/fonts/truetype/liberation/","/usr/share/fonts/liberation/"}){std::string p=std::string(base)+family+"-"+style+".ttf";if(std::filesystem::is_regular_file(p))return p;}
    return {};
}
struct Fonts {
    const Options& o;
    std::map<std::string,typography::Font> cache;
    std::vector<std::string> candidates;
    bool scanned=false;
    std::unique_ptr<detail::MathFont> math_face;
    std::string math_path;
    detail::MathFont& math(){
        if(!math_face){
            math_path=o.math_font;
            if(math_path.empty()){
                auto data=o.texlib.empty()?postscript::bundled_texlib():std::filesystem::path(o.texlib);
                auto path=data/"semantic-fonts"/"NotoSansMath-Regular.ttf";
                if(!std::filesystem::is_regular_file(path)&&!o.texlib.empty())path=postscript::bundled_texlib()/"semantic-fonts"/"NotoSansMath-Regular.ttf";
                math_path=path.string();
            }
            math_face=std::make_unique<detail::MathFont>(get(math_path));
        }
        return *math_face;
    }
    explicit Fonts(const Options& opts):o(opts){}
    std::string path(Style s)const{
        if(o.font_provider){auto p=o.font_provider(s.bold,s.italic,s.mono);if(p.empty())throw std::runtime_error("font provider returned empty primary path");return p;}
        if(s.mono){auto path=o.mono_font.empty()?default_font(s.bold,s.italic,true):o.mono_font;if(path.empty())throw std::runtime_error("monospace font missing");return path;}
        auto p=s.bold?(s.italic?o.bold_italic_font:o.bold_font):(s.italic?o.italic_font:o.font);
        if(p.empty()){if(!o.font.empty()&&!s.bold&&!s.italic)p=o.font;else p=default_font(s.bold,s.italic);}
        if(p.empty())throw std::runtime_error("font missing; configure explicit regular/bold/italic font paths");
        return p;
    }
    hb_font_t* get(const std::string& p){
        auto font=optional(p);
        if(!font)throw std::runtime_error("HarfBuzz could not open font "+p);
        return font;
    }
    const std::vector<std::string>& fallbacks(){
        if(scanned)return candidates;
        scanned=true;
        if(o.fallback_fonts_provider){candidates=o.fallback_fonts_provider();if(candidates.size()>4096)throw std::length_error("font provider fallback limit");return candidates;}
        std::vector<std::string> system;
        for(auto root:{"/usr/share/fonts","/usr/local/share/fonts"}){
            std::error_code ec;
            std::filesystem::recursive_directory_iterator it(root,std::filesystem::directory_options::skip_permission_denied,ec),end;
            for(;it!=end;it.increment(ec)){
                if(ec){ec.clear();continue;}
                auto p=it->path();
                if(it->is_regular_file(ec)&&(p.extension()==".ttf"||p.extension()==".TTF"))system.push_back(p.string());
                ec.clear();
            }
        }
        std::sort(system.begin(),system.end(),[](const auto& a,const auto& b){
            auto rank=[](const auto& p){return p.find("NotoSans")!=std::string::npos?0:1;};
            return std::make_tuple(rank(a),a)<std::make_tuple(rank(b),b);
        });
        if (const auto data=postscript::bundled_texlib(); !data.empty()) {
            for (auto file : {"NotoSansArabic-Regular.ttf", "NotoSansMath-Regular.ttf", "NotoSansSymbols2-Regular.ttf"}) {
                const auto asset=data/"semantic-fonts"/file;
                if (std::filesystem::is_regular_file(asset)) candidates.push_back(asset.string());
            }
        }
        candidates.insert(candidates.end(),system.begin(),system.end());
        return candidates;
    }
    hb_font_t* optional(const std::string& p){
        auto it=cache.find(p);if(it!=cache.end())return it->second.get();
        auto f=typography::open_font(p.c_str(),1000);
        auto r=f.get();cache.emplace(p,std::move(f));return r;
    }
};
struct GlueMark { double end; double stretch,shrink; unsigned stretch_order,shrink_order; bool space; };
struct ShapedDrawing {
    double x;
    size_t preceding_glues;
    std::shared_ptr<const graphics::Drawing> drawing;
};
struct Shaped {DisplayLine line;double width=0,size=0,ascent=0,descent=0; bool rtl=false,has_math=false;std::vector<GlueMark> glues;std::vector<ShapedDrawing> drawings;};
struct FontPart {size_t a,b;std::string path;hb_script_t script;};
std::vector<FontPart> font_parts(Fonts& fonts,const Block& b,Span s,const std::string& lang){
    const auto boundaries=typography::grapheme_boundaries(std::string_view(b.text).substr(s.a,s.b-s.a));
    auto primary=fonts.path(s.style);fonts.get(primary);
    struct Cluster {size_t a,b;hb_script_t script;std::string path;std::vector<uint32_t> required;};
    std::vector<Cluster> clusters;
    auto strong=[](hb_script_t script){return script!=HB_SCRIPT_COMMON&&script!=HB_SCRIPT_INHERITED&&script!=HB_SCRIPT_UNKNOWN;};
    for(size_t i=0;i+1<boundaries.size();++i){
        Cluster c{s.a+boundaries[i],s.a+boundaries[i+1],HB_SCRIPT_COMMON,{}, {}};
        for(size_t at=c.a;at<c.b;){
            uint32_t cp;size_t used;
            if(!mulib_utf8_decode((const unsigned char*)b.text.data()+at,c.b-at,&cp,&used))
                throw std::runtime_error("Unicode itemization failed");
            const auto script=hb_unicode_script(hb_unicode_funcs_get_default(),cp);
            if(strong(script))c.script=script;
            const auto* props=utf8proc_get_property(cp);
            if(!props->ignorable&&!(props->category>=UTF8PROC_CATEGORY_ZL&&props->category<=UTF8PROC_CATEGORY_CF))
                c.required.push_back(cp);
            at+=used;
        }
        clusters.push_back(std::move(c));
    }
    for(size_t i=0;i<clusters.size();++i)if(!strong(clusters[i].script)){
        if(i&&strong(clusters[i-1].script))clusters[i].script=clusters[i-1].script;
        else for(size_t j=i+1;j<clusters.size();++j)if(strong(clusters[j].script)){clusters[i].script=clusters[j].script;break;}
    }
    for(auto& c:clusters){
        auto covers=[&](hb_font_t* f){if(!f)return false;for(auto cp:c.required){hb_codepoint_t glyph;if(!hb_font_get_nominal_glyph(f,cp,&glyph))return false;}return true;};
        if(covers(fonts.get(primary)))c.path=primary;
        else {
            auto preferred=typography::preferred_font_names(lang,c.script);
            for(const auto& name:preferred){
                for(auto& path:fonts.fallbacks())if(path!=primary&&path.find(name)!=std::string::npos&&covers(fonts.optional(path))){c.path=path;break;}
                if(!c.path.empty())break;
            }
            if(c.path.empty())for(auto& path:fonts.fallbacks())if(path!=primary&&covers(fonts.optional(path))){c.path=path;break;}
            if(c.path.empty())throw std::runtime_error("font lacks glyph for text near "+b.text.substr(c.a,12));
        }
    }
    std::vector<FontPart> result;
    for(auto& c:clusters){
        if(!result.empty()&&result.back().path==c.path&&result.back().script==c.script)result.back().b=c.b;
        else result.push_back({c.a,c.b,c.path,c.script});
    }
    return result;
}
Shaped shape(Fonts& fonts,const Block& b,size_t a,size_t z,const std::string& lang,const typography::BidiParagraph* paragraph=nullptr){
    Shaped out;if(a==z)return out;
    for(auto& sp:b.spans)if(sp.b>a&&sp.a<z){if(sp.math)out.line.logical_text+=qm::linear(*sp.math);else if(sp.glue){if(!sp.kern)out.line.logical_text+=' ';}else if(!sp.drawing)out.line.logical_text+=b.text.substr(std::max(a,sp.a),std::min(z,sp.b)-std::max(a,sp.a));}
    const auto bidi=paragraph?paragraph->line(a,z-a):
        typography::BidiParagraph(std::string_view(b.text).substr(a,z-a),a).line(a,z-a);
    out.rtl=bidi.rtl;
    for(const auto& part:bidi.runs){
        size_t start=part.start,end=start+part.length;
        bool rtl=part.rtl;
        std::vector<Span> parts;for(auto& sp:b.spans)if(sp.b>start&&sp.a<end){auto cut=sp;cut.a=std::max(start,sp.a);cut.b=std::min(end,sp.b);parts.push_back(std::move(cut));}
        if(rtl)std::reverse(parts.begin(),parts.end());
        for(auto s:parts){
            if(s.glue){if(s.a+3!=s.b)throw std::runtime_error("split glue object");auto g=*s.glue;out.width+=texlayout::bp(g.width);if(!fixed_at(b,s.a))out.glues.push_back({out.width,texlayout::bp(g.stretch),texlayout::bp(g.shrink),g.stretch_order,g.shrink_order,false});out.size=std::max(out.size,s.style.size);continue;}
            if(s.drawing){
                if(s.a+3!=s.b)throw std::runtime_error("split drawing object");
                out.drawings.push_back({out.width,out.glues.size(),s.drawing});
                out.width+=s.drawing->width;
                out.ascent=std::max(out.ascent,s.drawing->height);
                out.descent=std::max(out.descent,s.drawing->depth);
                continue;
            }
            if(s.math){
                if(s.a+3!=s.b)throw std::runtime_error("split math object");
                auto& face=fonts.math();
                auto services=face.services();
                auto leaf=[&](std::string_view text,double size){Block tmp;auto style=s.style;style.size=size;style.italic=false;style.under=false;append(tmp,text,style);return shape(fonts,tmp,0,tmp.text.size(),lang);};
                services.inline_text=[&](std::string_view text,double size){
                    if(face.supports(text))return face.shape(text,size,false);
                    auto l=leaf(text,size);qm::Box b;b.metrics={l.width,l.ascent,l.descent};b.text.push_back({std::string(text),0,0,size,false});return b;
                };
                auto box=qm::typeset(*s.math,s.style.size,{},services);
                for(auto& mark:box.glyphs){
                    if(out.line.runs.empty()||out.line.runs.back().font_path!=fonts.math_path||out.line.runs.back().size!=mark.size)
                        out.line.runs.push_back({fonts.math_path,mark.size,{}});
                    out.line.runs.back().glyphs.push_back({mark.id,out.width+mark.x,mark.y,mark.advance,std::move(mark.logical),mark.scale_x,mark.scale_y});
                }
                for(auto& mark:box.text){auto l=leaf(mark.text,mark.size);for(auto& r:l.line.runs){for(auto& g:r.glyphs){g.x+=out.width+mark.x;g.y+=mark.y;}out.line.runs.push_back(std::move(r));}}
                for(auto& r:box.rules)out.line.rules.push_back({out.width+r.x,r.y,r.width,r.height});
                out.width+=box.metrics.width;out.ascent=std::max(out.ascent,box.metrics.ascent);out.descent=std::max(out.descent,box.metrics.descent);out.size=std::max(out.size,s.style.size);out.has_math=true;out.line.has_math=true;continue;
            }
            auto items=font_parts(fonts,b,s,lang);if(rtl)std::reverse(items.begin(),items.end());
            double startx=out.width;
            for(const auto& item:items){
            auto path=item.path;auto font=fonts.get(path);
            std::unique_ptr<hb_buffer_t,decltype(&hb_buffer_destroy)> run(hb_buffer_create(),hb_buffer_destroy);
            const int length=static_cast<int>(item.b-item.a);
            hb_buffer_add_utf8(run.get(),b.text.data()+item.a,length,0,length);
            hb_buffer_set_direction(run.get(),rtl?HB_DIRECTION_RTL:HB_DIRECTION_LTR);
            hb_buffer_set_script(run.get(),item.script);
            hb_buffer_set_language(run.get(),hb_language_from_string(lang.c_str(),-1));
            if(!hb_shape_full(font,run.get(),nullptr,0,nullptr)||!hb_buffer_allocation_successful(run.get()))
                throw std::runtime_error("font shaping failed");
            unsigned count;
            const auto* infos=hb_buffer_get_glyph_infos(run.get(),&count);
            const auto* positions=hb_buffer_get_glyph_positions(run.get(),nullptr);
            std::vector<unsigned> clusters;for(size_t g=0;g<count;++g)clusters.push_back(infos[g].cluster);
            clusters.push_back(unsigned(item.b-item.a));std::sort(clusters.begin(),clusters.end());clusters.erase(std::unique(clusters.begin(),clusters.end()),clusters.end());
            GlyphRun r{path,s.style.size,{}};unsigned previous=std::numeric_limits<unsigned>::max();double scale=s.style.size/1000;
            for(size_t g=0;g<count;++g){const auto& v=infos[g];const auto& p=positions[g];if(v.codepoint==0)throw std::runtime_error("font lacks glyph for text near "+b.text.substr(item.a+v.cluster,12));
                if(v.cluster>=item.b-item.a)throw std::runtime_error("invalid shaped cluster");
                auto j=std::upper_bound(clusters.begin(),clusters.end(),v.cluster);std::string logical;
                if(v.cluster!=previous&&j!=clusters.end())logical=b.text.substr(item.a+v.cluster,*j-v.cluster);
                r.glyphs.push_back({v.codepoint,out.width+p.x_offset*scale,p.y_offset*scale,p.x_advance*scale,std::move(logical)});out.width+=p.x_advance*scale;if(r.glyphs.back().logical==" "&&!fixed_at(b,item.a+v.cluster)){auto w=std::abs(p.x_advance*scale);out.glues.push_back({out.width,w*.5,w/3,0,0,true});}previous=v.cluster;}
            out.line.runs.push_back(std::move(r));
            }
            if(s.style.under&&out.width>startx)out.line.rules.push_back({startx,-s.style.size*.12,out.width-startx,std::max(.4,s.style.size*.045)});
            out.size=std::max(out.size,s.style.size);out.ascent=std::max(out.ascent,s.style.size);out.descent=std::max(out.descent,s.style.size*.3);
        }
    }
    return out;
}
struct Range {size_t a,b;texlayout::Fit fit;bool hyphen=false,ragged=false;};
Shaped shape_line(Fonts& fonts,const Block& b,size_t a,size_t z,const std::string& lang,const typography::BidiParagraph& paragraph,bool hyphen){
    auto line=shape(fonts,b,a,z,lang,&paragraph);if(!hyphen)return line;
    Style st;for(const auto& sp:b.spans)if(sp.a<z&&sp.b>=z){st=sp.style;break;}
    Block suffix;append(suffix,"-",st);auto h=shape(fonts,suffix,0,suffix.text.size(),lang);
    if(line.rtl){for(auto& r:line.line.runs)for(auto& g:r.glyphs)g.x+=h.width;for(auto&r:line.line.rules)r.x+=h.width;for(auto&g:line.glues)g.end+=h.width;for(auto&d:line.drawings)d.x+=h.width;}
    for(auto& run:h.line.runs){for(auto&g:run.glyphs){if(!line.rtl)g.x+=line.width;g.logical.clear();}line.line.runs.push_back(std::move(run));}
    line.width+=h.width;return line;
}
texlayout::Flex line_flex(const Shaped& l){texlayout::Flex f;f.natural=l.width;for(const auto&g:l.glues){f.stretch[g.stretch_order]+=g.stretch;f.shrink[g.shrink_order]+=g.shrink;}return f;}
std::vector<Range> break_lines(Fonts& fonts,const Block& b,size_t a,size_t z,double width,const std::string& lang,bool verify_smt,bool justify,const typography::BidiParagraph& paragraph,const Options& options){
    struct Point{size_t start,end;int penalty;bool hyphen;};
    std::map<size_t,Point> candidates;
    auto add=[&](size_t pos,bool hyphen,int penalty){
        if(pos<a||pos>z)return;
        if(pos!=a&&pos!=z)for(auto [lo,hi]:b.fixed)if(lo<pos&&pos<hi)return;
        size_t end=pos;while(end>a&&b.text[end-1]==' ')--end;
        for(const auto&sp:b.spans)if(sp.glue&&!sp.kern&&sp.b==end){end=sp.a;break;}
        candidates[pos]={pos,end,penalty,hyphen};
    };
    for(auto p:typography::break_opportunities(std::string_view(b.text).substr(a,z-a),lang))add(a+p.offset,p.hyphen,p.mandatory?-10000:p.hyphen?50:0);
    for(const auto&sp:b.spans)if(sp.glue&&!sp.kern&&sp.b>a&&sp.b<z)add(sp.b,false,0);
    for(auto [at,p]:b.penalties)if(at>a&&at<z)add(at,false,p);
    add(a,false,0);add(z,false,-10000);
    std::vector<Point> points;for(const auto& [_,p]:candidates)if(p.penalty<10000)points.push_back(p);
    if(points.size()>4096)throw std::runtime_error("paragraph has too many breakpoints; split it into smaller paragraphs");
    const auto n=points.size();
    if(n<2)throw std::runtime_error("paragraph has insufficient breakpoints");
    struct State{double cost=std::numeric_limits<double>::infinity();size_t prev=0;unsigned fitness=1;texlayout::Fit fit;bool ragged=false;};
    std::vector<std::array<State,4>> dp(n);dp[0][1].cost=0;
    std::vector<quotex::layout::Breakpoint> smt_points;std::vector<quotex::layout::Line> edges;
    if(verify_smt&&n>256)throw std::runtime_error("SMT line verification supports at most 256 breakpoints");
    const auto last=1+(n-2)*4;
    auto vertex=[&](size_t i,unsigned f){return i==0?size_t(0):i+1==n?last:1+(i-1)*4+f;};
    if(verify_smt)for(size_t j=0;j<=last;++j)smt_points.push_back({j,j==0?quotex::layout::BreakKind::start:j==last?quotex::layout::BreakKind::end:quotex::layout::BreakKind::ordinary});
    size_t work=0;
    for(size_t i=0;i+1<n;++i){
        if(std::none_of(dp[i].begin(),dp[i].end(),[](const State&state){return std::isfinite(state.cost);}))continue;
        auto start=points[i].start;while(start<z&&b.text[start]==' ')++start;
        for(size_t j=i+1;j<n;++j){
            auto end=points[j].end;bool forced=points[j].penalty<=-10000;
            if(end<=start){if(forced)break;continue;}
            work+=end-start;if(work>32*1024*1024)throw std::runtime_error("paragraph shaping work budget exceeded");
            auto l=shape_line(fonts,b,start,end,lang,paragraph,points[j].hyphen);auto f=line_flex(l);
            bool infinite=f.stretch[1]>0||f.stretch[2]>0||f.stretch[3]>0;
            bool ragged_line=(!justify||forced)&&!infinite;
            auto fit=options.layout_mode==LayoutMode::native?texlayout::fit(width-l.width,f,ragged_line):press_layout::pack(width,f,ragged_line).fit;
            if(fit.feasible){
                // A ragged nonfinal line still carries a slack cost so the
                // globally selected breaks do not degenerate to one-word lines.
                double ragged=(!justify&&!forced)?(width-l.width)*(width-l.width):0;
                // Shift each edge by a constant times its breakpoint span;
                // all complete paths receive the same shift. This preserves
                // negative penalty demerits in the unsigned SMT graph.
                for(unsigned prior=0;prior<4;++prior){
                    if(!std::isfinite(dp[i][prior].cost))continue;
                    double edge=texlayout::demerits(fit,points[j].penalty,prior,points[j].hyphen,points[i].hyphen)+ragged;
                    if(verify_smt){
                        constexpr double shift=100000000000.0;
                        edge=std::round(edge*1000)+shift*(j-i);
                        if(edge<0||edge>9007199254740991.0)throw std::runtime_error("SMT line cost outside exact integer bounds");
                        double actual=l.width;
                        if(fit.ratio>0)actual+=fit.ratio*f.stretch[fit.order];
                        if(fit.ratio<0)actual+=fit.ratio*f.shrink[fit.order];
                        edges.push_back({vertex(i,prior),vertex(j,fit.fitness),
                            static_cast<int64_t>(std::llround(actual*1000)),static_cast<uint64_t>(edge)});
                    }
                    auto cost=dp[i][prior].cost+edge;
                    if(cost<dp[j][fit.fitness].cost)dp[j][fit.fitness]={cost,i,prior,fit,ragged_line};
                }
            }
            // Negative kerns can make later candidates narrower; normally a
            // sufficiently overfull prefix bounds the active-node search.
            if(forced)break;
            if(!fit.feasible&&l.width>width*1.25&&std::none_of(b.spans.begin(),b.spans.end(),[](auto&s){return s.glue&&s.glue->width<0;}))break;
        }
    }
    unsigned fitness=0;for(unsigned i=1;i<4;++i)if(dp.back()[i].cost<dp.back()[fitness].cost)fitness=i;
    if(!std::isfinite(dp.back()[fitness].cost))throw std::runtime_error("no feasible line layout (box or word wider than text area)");
    if(verify_smt){auto answer=quotex::layout::break_lines(smt_points,edges,(int64_t)std::llround(width*1000));if(answer.status!=quotex::layout::Status::success||answer.cost!=static_cast<uint64_t>(dp.back()[fitness].cost))throw std::runtime_error("SMT line layout feasibility or cost verification failed");}
    std::vector<Range> result;for(size_t j=n-1;j;){auto state=dp[j][fitness];auto start=points[state.prev].start;while(start<z&&b.text[start]==' ')++start;result.push_back({start,points[j].end,state.fit,points[j].hyphen,state.ragged});j=state.prev;fitness=state.fitness;}
    std::reverse(result.begin(),result.end());
    if(options.layout_mode!=LayoutMode::native)for(size_t k=0;k<result.size();++k){
        const auto& r=result[k];auto l=shape_line(fonts,b,r.a,r.b,lang,paragraph,r.hyphen);auto f=line_flex(l);
        auto p=press_layout::pack(width,f,r.ragged);
        press_layout::verify(p,options.layout_mode==LayoutMode::certified,options.layout_evidence_sink);
    }
    return result;
}
void adjust_line(Shaped& l,texlayout::Fit fit,double area,double margin,bool center){
    auto amount=[&](const GlueMark& g){if(fit.ratio>0&&g.stretch_order==fit.order)return fit.ratio*g.stretch;if(fit.ratio<0&&g.shrink_order==fit.order)return fit.ratio*g.shrink;return 0.0;};
    double full=l.width;for(const auto&g:l.glues)full+=amount(g);
    auto shift=[&](double x){double extra=0;for(const auto& g:l.glues)if(x>=g.end-1e-8)extra+=amount(g);return extra;};
    double origin=margin+(center?(area-full)/2:l.rtl?area-full:0);
    for(auto& r:l.line.runs)for(auto&g:r.glyphs){auto old=g.x;g.x+=origin+shift(old);if(g.logical==" ")for(const auto&m:l.glues)if(m.space&&std::abs(m.end-(old+g.advance))<1e-6){g.advance+=amount(m);break;}}
    for(auto&r:l.line.rules){auto old=r.x;r.x+=origin+shift(old);r.width+=shift(old+r.width)-shift(old);}
    double preceding_adjustment=0;
    size_t glue_index=0;
    for(const auto& drawing:l.drawings){
        while(glue_index<drawing.preceding_glues)preceding_adjustment+=amount(l.glues[glue_index++]);
        l.line.drawings.push_back({drawing.x+origin+preceding_adjustment,0,*drawing.drawing});
    }
}

}
std::vector<GlyphRun> shape_drawing_text(std::string_view text,double size,std::string_view language,const Options& options){
    Fonts fonts(options);
    Block block;
    Style style;
    style.size=size;
    append(block,text,style);
    return shape(fonts,block,0,block.text.size(),std::string(language)).line.runs;
}

DisplayIR layout(const Document& d,const Options& options){
    if(options.layout_provider){
        auto result=options.layout_provider(d,options);
        if(result.pages.empty()||result.pages.size()>options.max_pages||result.pages.size()>4096)
            throw std::runtime_error("layout provider page count outside limits");
        for(const auto& page:result.pages){
            if(!std::isfinite(page.width)||!std::isfinite(page.height)||page.width<=0||page.height<=0||page.width>14400||page.height>14400)
                throw std::runtime_error("invalid layout provider page geometry");
            for(const auto& line:page.lines){
                for(const auto& run:line.runs){
                    if(run.font_path.empty()||!std::isfinite(run.size)||run.size<=0)throw std::runtime_error("invalid layout provider font run");
                    for(const auto& glyph:run.glyphs)if(!std::isfinite(glyph.x)||!std::isfinite(glyph.y)||!std::isfinite(glyph.advance)||!std::isfinite(glyph.scale_x)||!std::isfinite(glyph.scale_y)||glyph.scale_x<=0||glyph.scale_y<=0||glyph.scale_x>64||glyph.scale_y>64)throw std::runtime_error("invalid layout provider glyph geometry");
                }
                for(const auto& rule:line.rules)if(!std::isfinite(rule.x)||!std::isfinite(rule.y)||!std::isfinite(rule.width)||!std::isfinite(rule.height)||rule.width<0||rule.height<0)throw std::runtime_error("invalid layout provider rule geometry");
                for(const auto& drawing:line.drawings){
                    if(!std::isfinite(drawing.x)||!std::isfinite(drawing.y))
                        throw std::runtime_error("invalid layout provider drawing geometry");
                    drawing.drawing.validate();
                }
            }
        }
        return result;
    }
    Options o=options;
#ifndef QUOINSTONE_PRESS_CERTIFICATES
    if(o.layout_mode==LayoutMode::certified)throw std::runtime_error("certified layout requires QUOINSTONE_PRESS_CERTIFICATES");
#endif
    if(o.use_document_geometry&&d.a4){o.page_width=595.276;o.page_height=841.89;}
    if(o.use_document_font_size)o.font_size=d.font_size;
    if(!std::isfinite(o.page_width)||!std::isfinite(o.page_height)||!std::isfinite(o.margin)||!std::isfinite(o.font_size)||o.page_width<=2*o.margin+30||o.page_height<=2*o.margin+30||o.margin<0||o.page_width>14400||o.page_height>14400||o.font_size<6||o.font_size>72||!o.max_pages||o.max_pages>4096)throw std::runtime_error("invalid page geometry");
    Fonts fonts(o);std::vector<Block> bs;size_t note_counter=0;blocks(bs,d.root,o.font_size,note_counter);DisplayIR result;
    struct VLine { DisplayLine line;double height=0,ascent=0; };
    struct VItem { std::optional<VLine> line;texlayout::Glue glue;int penalty=0;bool forced=false;std::vector<VLine> notes; };
    std::vector<VItem> vertical;size_t semantic_id=0;
    const double area=o.page_width-2*o.margin,goal=o.page_height-2*o.margin;
    auto space=[&](double bp){if(bp!=0){VItem item;item.glue.width=texlayout::from_bp(bp);vertical.push_back(std::move(item));}};
    auto place=[&](Shaped shaped,const Range& range,double width,const Block& b,size_t id,double nominal){
        adjust_line(shaped,range.fit,width,o.margin+b.indent,b.center);
        const double ascent=std::max(shaped.size,shaped.ascent);
        const auto top=shaped.line.drawings.empty()?shaped.ascent:ascent;
        double height=std::max(std::max(shaped.size,nominal)*1.45,top+shaped.descent+nominal*.15);
        if(height>goal)throw std::runtime_error("formula, drawing or line exceeds page height");
        shaped.line.semantic_id=id;shaped.line.semantic_role=b.role;
        return VLine{std::move(shaped.line),height,ascent};
    };
    auto note_lines=[&](const Block& b){std::vector<VLine> out;auto id=++semantic_id;auto nominal=std::max(6.0,o.font_size*.75);
        for(size_t a=0;a<b.text.size();){size_t z=b.text.find('\n',a);if(z==std::string::npos)z=b.text.size();
            if(a<z){typography::BidiParagraph paragraph(std::string_view(b.text).substr(a,z-a),a);
                for(const auto& r:break_lines(fonts,b,a,z,area,d.language,false,false,paragraph,o))out.push_back(place(shape_line(fonts,b,r.a,r.b,d.language,paragraph,r.hyphen),r,area,b,id,nominal));}
            a=z==b.text.size()?z:z+1;
        }return out;
    };
    for(auto& b:bs){
        if(b.page){VItem item;item.forced=true;vertical.push_back(std::move(item));continue;}
        if(b.vertical){VItem item;item.glue=*b.vertical;vertical.push_back(item);continue;}
        if(b.text.empty()){
            for(const auto&[at,p]:b.penalties){(void)at;if(p<=-10000){VItem item;item.forced=true;vertical.push_back(item);}else for(auto it=vertical.rbegin();it!=vertical.rend()&&!it->forced;++it)if(it->line){it->penalty=p;break;}}
            continue;
        }
        double width=area-b.indent;if(width<20)throw std::runtime_error("indent exceeds text area");
        space(b.before);auto id=++semantic_id;std::vector<size_t> line_indices;
        for(size_t a=0;a<b.text.size();){
            size_t z=b.text.find('\n',a);if(z==std::string::npos)z=b.text.size();while(a<z&&b.text[a]==' ')++a;
            if(a<z){
                typography::BidiParagraph paragraph(std::string_view(b.text).substr(a,z-a),a);
                auto lines=break_lines(fonts,b,a,z,width,d.language,o.verify_smt,o.justify&&!b.center&&!b.heading,paragraph,o);
                for(auto range:lines){
                    VItem item;item.line=place(shape_line(fonts,b,range.a,range.b,d.language,paragraph,range.hyphen),range,width,b,id,o.font_size);
                    for(const auto& note:b.notes)if(note.at>=range.a&&note.at<range.b){auto children=note_lines(*note.block);item.notes.insert(item.notes.end(),std::make_move_iterator(children.begin()),std::make_move_iterator(children.end()));}
                    line_indices.push_back(vertical.size());vertical.push_back(std::move(item));
                }
            }else space(o.font_size*1.45);
            a=z==b.text.size()?z:z+1;
        }
        if(line_indices.size()>1){for(size_t i=0;i+1<line_indices.size();++i){auto& item=vertical[line_indices[i]];item.penalty=b.keep?10000:(i==0||i+2==line_indices.size())?150:0;}}
        if(b.heading&&!line_indices.empty())vertical[line_indices.back()].penalty=1000;
        space(b.after);
    }
    auto new_page=[&]{if(result.pages.size()==o.max_pages)throw std::runtime_error("page limit exceeded");result.pages.push_back({o.page_width,o.page_height,{}});};
    auto emit=[&](VLine line,double y){
        const double baseline=y-line.ascent;
        for(auto& r:line.line.runs)for(auto&g:r.glyphs)g.y+=baseline;
        for(auto& r:line.line.rules)r.y+=baseline;
        for(auto& drawing:line.line.drawings)drawing.y+=baseline;
        result.pages.back().lines.push_back(std::move(line.line));
    };
    // Page builder: find least-cost vertical breaks within each forced-break
    // segment, discarding leading/trailing glue. The candidate height includes
    // bottom insertion material, and finite shrink is never exceeded.
    auto paginate=[&](size_t begin,size_t end){
        std::vector<size_t> lines;for(size_t i=begin;i<end;++i)if(vertical[i].line)lines.push_back(i);if(lines.empty())return;
        const auto n=lines.size();std::vector<double> cost(n+1,std::numeric_limits<double>::infinity());std::vector<size_t> prev(n+1,n+1);std::vector<texlayout::Fit> fits(n+1);cost[0]=0;size_t work=0;
        for(size_t i=0;i<n;++i){if(!std::isfinite(cost[i]))continue;texlayout::Flex f;double notes=0;size_t cursor=lines[i];
            for(size_t j=i;j<n;++j){if(++work>8*1024*1024)throw std::runtime_error("page breaking budget exceeded");auto at=lines[j];
                while(cursor<=at){const auto& item=vertical[cursor++];if(item.line){f.natural+=item.line->height;for(const auto&note:item.notes)notes+=note.height;}else texlayout::add(f,item.glue);}
                double reserve=notes?notes+o.font_size:0;auto delta=goal-reserve-f.natural;
                bool infinite=f.stretch[1]>0||f.stretch[2]>0||f.stretch[3]>0;
                auto fit=texlayout::fit(delta,f,j+1==n&&!infinite);if(!fit.feasible){if(delta<-goal)break;continue;}
                int p=j+1==n?0:vertical[at].penalty;if(p>=10000)continue;
                // Prefer full intermediate pages. Flexible vskip contributes
                // cubic badness; final pages remain ragged unless fil glue
                // occurs inside the page.
                double bad=j+1==n?0:std::max(0.0,delta)*std::max(0.0,delta)+fit.badness;
                double edge=1+bad+double(std::max(0,p))*std::max(0,p)/100.0-double(std::max(0,-p))*std::max(0,-p)/100.0;
                auto total=cost[i]+edge;if(total<cost[j+1]){cost[j+1]=total;prev[j+1]=i;fits[j+1]=fit;}
                if(cursor<end&&delta<0&&std::none_of(vertical.begin()+cursor,vertical.begin()+end,[](const auto& v){return !v.line&&v.glue.width<0;}))break;
            }
        }
        if(prev[n]==n+1)throw std::runtime_error("no feasible page break (box or insertion too tall)");
        std::vector<std::pair<size_t,size_t>> pages;for(size_t j=n;j;j=prev[j])pages.push_back({prev[j],j});std::reverse(pages.begin(),pages.end());
        for(auto[i,j]:pages){new_page();double y=o.page_height-o.margin;auto fit=fits[j];std::vector<VLine> notes;double notes_height=0;
            for(size_t k=lines[i];k<=lines[j-1];++k){auto& item=vertical[k];if(item.line){emit(std::move(*item.line),y);y-=item.line->height;for(auto&note:item.notes){notes_height+=note.height;notes.push_back(std::move(note));}}else{
                    auto g=item.glue;double adjustment=0;if(fit.ratio>0&&fit.order==g.stretch_order)adjustment=texlayout::bp(g.stretch)*fit.ratio;if(fit.ratio<0&&fit.order==g.shrink_order)adjustment=texlayout::bp(g.shrink)*fit.ratio;y-=texlayout::bp(g.width)+adjustment;
                }}
            if(!notes.empty()){double note_y=o.margin+notes_height;for(auto&note:notes){auto h=note.height;emit(std::move(note),note_y);note_y-=h;}}
        }
    };
    size_t segment=0;for(size_t i=0;i<vertical.size();++i)if(vertical[i].forced){paginate(segment,i);segment=i+1;}paginate(segment,vertical.size());
    if(result.pages.empty())new_page();
    return result;
}
}
