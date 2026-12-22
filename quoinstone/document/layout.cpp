#include <quoinstone/document.hpp>
#include <quoinstone/math.hpp>
#include <mulib-bidi.h>
#include <mulib-fontshape.h>
// Keep this private implementation independent of the optional Unicode adapter.
#define mulib_unibreak_find quoinstone_layout_unibreak_find
#define MULIB_IMPL_UNIBREAK
#include <mulib-unibreak.h>
#undef MULIB_IMPL_UNIBREAK
#undef mulib_unibreak_find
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
struct Span {size_t a,b;Style style;std::shared_ptr<qm::Formula> math={};};
struct Block {std::string text;std::vector<Span> spans;double before=0,after=5,indent=0;bool center=false,page=false,heading=false;};
void append(Block& b,std::string_view s,Style style){
    if(s.empty())return;
    if(!b.spans.empty()&&!b.spans.back().math&&b.spans.back().style==style)b.spans.back().b+=s.size();
    else b.spans.push_back({b.text.size(),b.text.size()+s.size(),style});
    b.text+=s;
}
void inline_text(Block& b,const DocumentNode& n,Style style){
    auto k=n.kind;
    if(k=="text"||k=="ref"||k=="tocentry"){append(b,n.text,style);return;}
    if(k=="label")return;
    if(k=="break"){append(b,"\n",style);return;}
    if(k=="strong")style.bold=true;
    if(k=="em")style.italic=true;
    if(k=="underline")style.under=true;
    if(k=="mono")style.mono=true;
    if(k=="math"||k=="displaymath"){
        auto formula=std::make_shared<qm::Formula>(math_formula(n));
        if(formula->display)style.size*=1.15;
        size_t a=b.text.size();b.text+="\xEF\xBF\xBC";
        b.spans.push_back({a,b.text.size(),style,std::move(formula)});return;
    }
    if(k=="frac"&&n.children.size()==2){append(b,"(",style);inline_text(b,n.children[0],style);append(b,")/",style);append(b,"(",style);inline_text(b,n.children[1],style);append(b,")",style);return;}
    if(k=="sqrt")append(b,"√(",style);
    if(k=="sup")append(b,"^",style);
    if(k=="sub")append(b,"_",style);
    if(k=="footnote")append(b," (",style);
    if(k=="cite")append(b,"[",style);
    if(k=="href"&&n.children.size()==2){style.under=true;inline_text(b,n.children[1],style);return;}
    for(auto& c:n.children)inline_text(b,c,style);
    if(k=="sqrt"||k=="footnote")append(b,")",style);
    if(k=="cite")append(b,"]",style);
}
void blocks(std::vector<Block>& out,const DocumentNode& n,double size,double indent=0,bool center=false){
    auto k=n.kind;
    if(k=="pagebreak"){Block b;b.page=true;out.push_back(std::move(b));return;}
    if(k=="ul"||k=="ol"){
        unsigned number=0;for(auto&item:n.children){size_t start=out.size();blocks(out,item,size,indent+16,center);if(out.size()>start){auto& b=out[start];Block prefix;prefix.indent=b.indent;prefix.before=b.before;prefix.after=b.after;prefix.center=b.center;append(prefix,k=="ul"?"• ":std::to_string(++number)+". ",Style{false,false,false,size});auto shift=prefix.text.size();prefix.text+=b.text;for(auto s:b.spans){s.a+=shift;s.b+=shift;prefix.spans.push_back(s);}b=std::move(prefix);}}return;
    }
    if(k=="toc"){Block title;title.heading=true;title.before=8;append(title,"Contents",Style{true,false,false,size*1.35});out.push_back(std::move(title));for(auto& e:n.children){Block b;b.indent=indent+8;append(b,e.tags.at("number")+" "+e.text,Style{false,false,false,size});out.push_back(std::move(b));}return;}
    if(k=="document"||k=="group"||k=="li"||k=="blockquote"||k=="center"||k=="titleblock"){
        for(auto& c:n.children)blocks(out,c,size,indent+(k=="blockquote"?24:0),center||k=="center"||k=="titleblock");
        return;
    }
    Block b;b.indent=indent;b.center=center||k=="displaymath";Style s{false,false,false,size};
    if(k=="h1"||k=="h2"||k=="h3"){b.heading=true;b.before=12;b.after=7;s.bold=true;s.size*=k=="h1"?1.5:k=="h2"?1.3:1.15;if(auto i=n.tags.find("number");i!=n.tags.end())append(b,i->second+" ",s);}
    inline_text(b,n,s);if(!b.text.empty())out.push_back(std::move(b));
}
std::string default_font(bool bold,bool italic,bool mono=false){
    std::string file=bold?(italic?"DejaVuSans-BoldOblique.ttf":"DejaVuSans-Bold.ttf"):(italic?"DejaVuSans-Oblique.ttf":"DejaVuSans.ttf");
    if(mono)file.insert(10,"Mono");
    for(auto base:{"/usr/share/fonts/truetype/dejavu/","/usr/share/fonts/TTF/","/usr/local/share/fonts/"}){std::string p=std::string(base)+file;if(std::filesystem::is_regular_file(p))return p;}
    std::string family=mono?"LiberationMono":"LiberationSans";
    std::string style=bold?(italic?"BoldItalic":"Bold"):(italic?"Italic":"Regular");
    for(auto base:{"/usr/share/fonts/truetype/liberation/","/usr/share/fonts/liberation/"}){std::string p=std::string(base)+family+"-"+style+".ttf";if(std::filesystem::is_regular_file(p))return p;}
    return {};
}
struct Fonts {
    const Options& o;
    std::map<std::string,std::unique_ptr<mulib_fontshape_t,decltype(&mulib_fontshape_close)>> cache;
    std::vector<std::string> candidates;
    bool scanned=false;
    explicit Fonts(const Options& opts):o(opts){}
    std::string path(Style s)const{
        if(s.mono){auto path=o.mono_font.empty()?default_font(s.bold,s.italic,true):o.mono_font;if(path.empty())throw std::runtime_error("monospace font missing");return path;}
        auto p=s.bold?(s.italic?o.bold_italic_font:o.bold_font):(s.italic?o.italic_font:o.font);
        if(p.empty()){if(!o.font.empty()&&!s.bold&&!s.italic)p=o.font;else p=default_font(s.bold,s.italic);}
        if(p.empty())throw std::runtime_error("font missing; configure explicit regular/bold/italic font paths");
        return p;
    }
    mulib_fontshape_t* get(const std::string& p){
        auto it=cache.find(p);if(it!=cache.end())return it->second.get();
        auto f=std::unique_ptr<mulib_fontshape_t,decltype(&mulib_fontshape_close)>(mulib_fontshape_open(p.c_str(),0,1000,nullptr),mulib_fontshape_close);
        if(!f)throw std::runtime_error("HarfBuzz could not open font "+p);
        auto r=f.get();cache.emplace(p,std::move(f));return r;
    }
    const std::vector<std::string>& fallbacks(){
        if(scanned)return candidates;
        scanned=true;
        for(auto root:{"/usr/share/fonts","/usr/local/share/fonts"}){
            std::error_code ec;
            std::filesystem::recursive_directory_iterator it(root,std::filesystem::directory_options::skip_permission_denied,ec),end;
            for(;it!=end;it.increment(ec)){
                if(ec){ec.clear();continue;}
                auto p=it->path();
                if(it->is_regular_file(ec)&&(p.extension()==".ttf"||p.extension()==".TTF"))candidates.push_back(p.string());
                ec.clear();
            }
        }
        std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){
            auto rank=[](const auto& p){return p.find("NotoSans")!=std::string::npos?0:1;};
            return std::make_tuple(rank(a),a)<std::make_tuple(rank(b),b);
        });
        return candidates;
    }
    mulib_fontshape_t* optional(const std::string& p){
        auto it=cache.find(p);if(it!=cache.end())return it->second.get();
        auto f=std::unique_ptr<mulib_fontshape_t,decltype(&mulib_fontshape_close)>(mulib_fontshape_open(p.c_str(),0,1000,nullptr),mulib_fontshape_close);
        auto r=f.get();cache.emplace(p,std::move(f));return r;
    }
};
struct Bidi {
    std::unique_ptr<mulib_uniproc_t,decltype(&mulib_uniproc_close)> ctx{mulib_uniproc_open(nullptr,0),mulib_uniproc_close};
    Bidi(){if(!ctx)throw std::runtime_error("ICU runtime is required for paged Unicode output");}
};
struct Shaped {DisplayLine line;double width=0,size=0,ascent=0,descent=0; bool rtl=false,has_math=false;};
struct FontPart {size_t a,b;std::string path,script;};
std::vector<FontPart> font_parts(Fonts& fonts,Bidi& bidi,const Block& b,Span s){
    mulib_unibreak_boundary_t* raw=nullptr;size_t count=0;
    if(quoinstone_layout_unibreak_find(bidi.ctx.get(),MULIB_UNIBREAK_GRAPHEME,nullptr,b.text.data()+s.a,s.b-s.a,&raw,&count))
        throw std::runtime_error("Unicode grapheme detection failed");
    std::unique_ptr<mulib_unibreak_boundary_t,decltype(&std::free)> boundaries(raw,std::free);
    auto primary=fonts.path(s.style);fonts.get(primary);
    struct Cluster {size_t a,b;std::string script,path;std::vector<uint32_t> required;};
    std::vector<Cluster> clusters;
    for(size_t i=0;i+1<count;++i){
        Cluster c{s.a+raw[i].offset,s.a+raw[i+1].offset,"Zyyy",{}, {}};
        for(size_t at=c.a;at<c.b;){
            uint32_t cp;size_t used;char script[5];int ignorable,category;
            if(!mulib_utf8_decode((const unsigned char*)b.text.data()+at,c.b-at,&cp,&used)||
               mulib_uniproc_script(bidi.ctx.get(),cp,script,&ignorable)||
               mulib_uniproc_properties(bidi.ctx.get(),cp,&category,nullptr,nullptr,nullptr))
                throw std::runtime_error("Unicode itemization failed");
            if(std::string_view(script)!="Zyyy"&&std::string_view(script)!="Zinh")c.script=script;
            if(!ignorable&&!(category>=13&&category<=16))c.required.push_back(cp);
            at+=used;
        }
        clusters.push_back(std::move(c));
    }
    for(size_t i=0;i<clusters.size();++i)if(clusters[i].script=="Zyyy"||clusters[i].script=="Zinh"){
        if(i&&clusters[i-1].script!="Zyyy"&&clusters[i-1].script!="Zinh")clusters[i].script=clusters[i-1].script;
        else for(size_t j=i+1;j<clusters.size();++j)if(clusters[j].script!="Zyyy"&&clusters[j].script!="Zinh"){clusters[i].script=clusters[j].script;break;}
    }
    for(auto& c:clusters){
        auto covers=[&](mulib_fontshape_t* f){if(!f)return false;for(auto cp:c.required)if(mulib_fontshape_covers(f,cp)!=1)return false;return true;};
        if(covers(fonts.get(primary)))c.path=primary;
        else {
            for(auto& path:fonts.fallbacks())if(path!=primary&&covers(fonts.optional(path))){c.path=path;break;}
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
Shaped shape(Fonts& fonts,Bidi& bidi,const Block& b,size_t a,size_t z,const std::string& lang){
    Shaped out;if(a==z)return out;
    for(auto& sp:b.spans)if(sp.b>a&&sp.a<z){if(sp.math)out.line.logical_text+=qm::linear(sp.math->root);else out.line.logical_text+=b.text.substr(std::max(a,sp.a),std::min(z,sp.b)-std::max(a,sp.a));}
    mulib_bidi_result_t res{};
    if(mulib_bidi_resolve(bidi.ctx.get(),b.text.data()+a,z-a,-1,&res))throw std::runtime_error("Unicode bidi resolution failed");
    struct Cleanup {mulib_bidi_result_t* p;~Cleanup(){mulib_bidi_destroy(p);}} cleanup{&res};
    out.rtl=res.paragraph_level%2;
    for(size_t ri=0;ri<res.count;++ri){
        size_t start=a+res.runs[ri].start,end=start+res.runs[ri].length;
        bool rtl=res.runs[ri].level%2;
        std::vector<Span> parts;for(auto& sp:b.spans)if(sp.b>start&&sp.a<end)parts.push_back({std::max(start,sp.a),std::min(end,sp.b),sp.style,sp.math});
        if(rtl)std::reverse(parts.begin(),parts.end());
        for(auto s:parts){
            if(s.math){
                if(s.a+3!=s.b)throw std::runtime_error("split math object");
                auto leaf=[&](std::string_view text,double size,bool italic){Block tmp;auto st=s.style;st.size=size;st.italic=italic;st.under=false;append(tmp,text,st);return shape(fonts,bidi,tmp,0,tmp.text.size(),lang);};
                auto box=qm::typeset(s.math->root,s.style.size,[&](std::string_view text,double size,bool italic){auto l=leaf(text,size,italic);return qm::Metrics{l.width,size*.85,size*.25};});
                for(auto& mark:box.text){auto l=leaf(mark.text,mark.size,mark.italic);for(auto& r:l.line.runs){for(auto& g:r.glyphs){g.x+=out.width+mark.x;g.y+=mark.y;}out.line.runs.push_back(std::move(r));}}
                for(auto& r:box.rules)out.line.rules.push_back({out.width+r.x,r.y,r.width,r.height});
                out.width+=box.metrics.width;out.ascent=std::max(out.ascent,box.metrics.ascent);out.descent=std::max(out.descent,box.metrics.descent);out.size=std::max(out.size,s.style.size);out.has_math=true;continue;
            }
            auto items=font_parts(fonts,bidi,b,s);if(rtl)std::reverse(items.begin(),items.end());
            double startx=out.width;
            for(const auto& item:items){
            auto path=item.path;auto font=fonts.get(path);
            mulib_fontshape_options_t opt{};opt.direction=rtl?"rtl":"ltr";opt.language=lang.c_str();opt.script=item.script.c_str();
            mulib_fontshape_run_t run{};
            if(mulib_fontshape_shape(font,b.text.data()+item.a,item.b-item.a,&opt,&run))throw std::runtime_error("font shaping failed");
            struct RunCleanup{mulib_fontshape_run_t*p;~RunCleanup(){mulib_fontshape_run_destroy(p);}} rc{&run};
            std::vector<unsigned> clusters;for(size_t g=0;g<run.count;++g)clusters.push_back(run.glyphs[g].cluster);
            clusters.push_back(unsigned(item.b-item.a));std::sort(clusters.begin(),clusters.end());clusters.erase(std::unique(clusters.begin(),clusters.end()),clusters.end());
            GlyphRun r{path,s.style.size,{}};unsigned previous=std::numeric_limits<unsigned>::max();double scale=s.style.size/1000;
            for(size_t g=0;g<run.count;++g){auto v=run.glyphs[g];if(v.glyph==0)throw std::runtime_error("font lacks glyph for text near "+b.text.substr(item.a+v.cluster,12));
                if(v.cluster>=item.b-item.a)throw std::runtime_error("invalid shaped cluster");
                auto j=std::upper_bound(clusters.begin(),clusters.end(),v.cluster);std::string logical;
                if(v.cluster!=previous&&j!=clusters.end())logical=b.text.substr(item.a+v.cluster,*j-v.cluster);
                r.glyphs.push_back({v.glyph,out.width+v.x_offset*scale,v.y_offset*scale,v.x_advance*scale,std::move(logical)});out.width+=v.x_advance*scale;previous=v.cluster;}
            out.line.runs.push_back(std::move(r));
            }
            if(s.style.under&&out.width>startx)out.line.rules.push_back({startx,-s.style.size*.12,out.width-startx,std::max(.4,s.style.size*.045)});
            out.size=std::max(out.size,s.style.size);out.ascent=std::max(out.ascent,s.style.size);out.descent=std::max(out.descent,s.style.size*.3);
        }
    }
    return out;
}
struct Range{size_t a,b;};
std::vector<Range> break_lines(Fonts& fonts,Bidi& bidi,const Block& b,size_t a,size_t z,double width,const std::string& lang,bool verify_smt){
    // Use real glyph advances for feasible edges. Keep the final line ragged,
    // penalize slack and bound candidate work. Bidi resolution happens per line.
    std::vector<size_t> starts{a};for(size_t i=a;i<z;++i)if(b.text[i]==' '&&i+1<z&&b.text[i+1]!=' ')starts.push_back(i+1);starts.push_back(z);
    if(starts.size()>4096)throw std::runtime_error("paragraph has too many breakpoints; split it into smaller paragraphs");
    auto end=[&](size_t j){size_t p=starts[j];while(p>a&&b.text[p-1]==' ')--p;return p;};
    const auto n=starts.size();std::vector<double> cost(n,std::numeric_limits<double>::infinity());std::vector<size_t> prev(n,n);cost[0]=0;
    std::vector<quotex::layout::Breakpoint> points;std::vector<quotex::layout::Line> edges;
    if(verify_smt&&n>256)throw std::runtime_error("SMT line verification supports at most 256 breakpoints");
    for(size_t i=0;i<n;++i)points.push_back({starts[i],i==0?quotex::layout::BreakKind::start:i+1==n?quotex::layout::BreakKind::end:quotex::layout::BreakKind::ordinary});
    size_t work=0;
    for(size_t i=0;i+1<n;++i){
        if(!std::isfinite(cost[i]))continue;
        for(size_t j=i+1;j<n;++j){
            auto e=end(j);if(e<=starts[i])continue;
            work+=e-starts[i];if(work>32*1024*1024)throw std::runtime_error("paragraph shaping work budget exceeded");
            auto measured=shape(fonts,bidi,b,starts[i],e,lang).width;
            // The SMT adapter checks the same width limit after monotonic
            // rounding to thousandths.  Accepting a tolerance here would let
            // the normal path overflow and make verification mode disagree.
            if(measured>width){if(j==i+1)throw std::runtime_error("word wider than the text area; add a break or increase page width");break;}
            auto slack=width-measured;double penalty=j+1==n?1:1+slack*slack;
            if(verify_smt)edges.push_back({i,j,(int64_t)std::llround(measured*1000),(uint64_t)std::llround(penalty*100)});
            if(cost[i]+penalty<cost[j]){cost[j]=cost[i]+penalty;prev[j]=i;}
        }
    }
    if(prev.back()==n)throw std::runtime_error("no feasible line layout");
    if(verify_smt){auto answer=quotex::layout::break_lines(points,edges,(int64_t)std::llround(width*1000));if(answer.status!=quotex::layout::Status::success)throw std::runtime_error("SMT line layout verification failed");}
    std::vector<Range> result;for(size_t j=n-1;j;j=prev[j])result.push_back({starts[prev[j]],end(j)});std::reverse(result.begin(),result.end());return result;
}
}
DisplayIR layout(const Document& d,const Options& options){
    Options o=options;
    if(o.use_document_geometry&&d.a4){o.page_width=595.276;o.page_height=841.89;}
    if(o.use_document_font_size)o.font_size=d.font_size;
    if(!std::isfinite(o.page_width)||!std::isfinite(o.page_height)||!std::isfinite(o.margin)||!std::isfinite(o.font_size)||o.page_width<=2*o.margin+30||o.page_height<=2*o.margin+30||o.margin<0||o.page_width>14400||o.page_height>14400||o.font_size<6||o.font_size>72||!o.max_pages||o.max_pages>4096)throw std::runtime_error("invalid page geometry");
    Fonts fonts(o);Bidi bidi;std::vector<Block> bs;blocks(bs,d.root,o.font_size);DisplayIR result;double y=0;
    auto page=[&]{if(result.pages.size()==o.max_pages)throw std::runtime_error("page limit exceeded");result.pages.push_back({o.page_width,o.page_height,{}});y=o.page_height-o.margin;};
    page();
    for(auto& b:bs){
        if(b.page){if(!result.pages.back().lines.empty())page();continue;}
        double width=o.page_width-2*o.margin-b.indent;if(width<20)throw std::runtime_error("indent exceeds text area");
        y-=b.before;
        if(b.heading&&y-o.font_size*3<o.margin&&!result.pages.back().lines.empty())page();
        for(size_t a=0;a<b.text.size();){
            size_t z=b.text.find('\n',a);if(z==std::string::npos)z=b.text.size();while(a<z&&b.text[a]==' ')++a;
            if(a<z){
                auto lines=break_lines(fonts,bidi,b,a,z,width,d.language,o.verify_smt);
                for(auto range:lines){
                    auto l=shape(fonts,bidi,b,range.a,range.b,d.language);
                    double height=std::max(std::max(l.size,o.font_size)*1.45,l.ascent+l.descent+o.font_size*.15);
                    if(height>o.page_height-2*o.margin)throw std::runtime_error("formula or line exceeds page height");
                    if(y-height<o.margin)page();
                    double x=o.margin+b.indent+(b.center?(width-l.width)/2:l.rtl?width-l.width:0),baseline=y-std::max(l.size,l.ascent);
                    // Stretch spaces on nonterminal LTR lines only.
                    double stretch=0;size_t spaces=0;
                    if(o.justify&&!l.has_math&&!b.center&&!l.rtl&&!b.heading&&range.b<z){for(auto& r:l.line.runs)for(auto&g:r.glyphs)if(g.logical==" ")++spaces;if(spaces)stretch=std::min((width-l.width)/spaces,l.size*.35);}
                    double extra=0;
                    for(auto& r:l.line.runs)for(auto&g:r.glyphs){g.x+=x+extra;g.y+=baseline;if(g.logical==" ")extra+=stretch;}
                    for(auto& r:l.line.rules){r.x+=x;r.y+=baseline;}
                    result.pages.back().lines.push_back(std::move(l.line));y-=height;
                }
            }else y-=o.font_size*1.45;
            a=z==b.text.size()?z:z+1;
        }
        y-=b.after;
    }
    return result;
}
}
