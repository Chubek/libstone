#include <quoinstone/document.hpp>
#include <quoinstone/graphics.hpp>
#include <quoinstone/math.hpp>
#include "typography.hpp"
#include <libfront/ASTSerializer.hpp>
#include <mulib-pdfstructure.h>
#include <mulib-sfnt.h>
#include <mulib-zip.h>
#include <mulib-utf8.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace quoinstone::document {
std::vector<GlyphRun> shape_drawing_text(std::string_view text, double size,
                                       std::string_view language, const Options&);

namespace {
std::string xml(std::string_view s){
    std::string r;
    for(size_t i=0;i<s.size();){
        const auto first=static_cast<unsigned char>(s[i]);
        unsigned cp=first;size_t length=1;
        if(first>=0xC2&&first<=0xDF){cp=first&0x1F;length=2;}
        else if(first>=0xE0&&first<=0xEF){cp=first&0x0F;length=3;}
        else if(first>=0xF0&&first<=0xF4){cp=first&0x07;length=4;}
        else if(first>=0x80)throw std::runtime_error("invalid UTF-8 in XML output");
        if(length>s.size()-i)throw std::runtime_error("invalid UTF-8 in XML output");
        for(size_t j=1;j<length;++j){
            auto c=static_cast<unsigned char>(s[i+j]);
            if((c&0xC0)!=0x80)throw std::runtime_error("invalid UTF-8 in XML output");
            cp=(cp<<6)|(c&0x3F);
        }
        if((length==2&&cp<0x80)||(length==3&&cp<0x800)||(length==4&&cp<0x10000)||
           cp>0x10FFFF||(cp>=0xD800&&cp<=0xDFFF))
            throw std::runtime_error("invalid UTF-8 in XML output");
        if(!(cp==0x9||cp==0xA||cp==0xD||(cp>=0x20&&cp<=0xD7FF)||
             (cp>=0xE000&&cp<=0xFFFD)||(cp>=0x10000&&cp<=0x10FFFF)))
            throw std::runtime_error("invalid XML character");
        switch(cp){
            case '&':r+="&amp;";break;case '<':r+="&lt;";break;
            case '>':r+="&gt;";break;case '"':r+="&quot;";break;
            case '\'':r+="&apos;";break;
            case '\t':r+="&#9;";break;case '\n':r+="&#10;";break;
            case '\r':r+="&#13;";break;
            default:r.append(s.substr(i,length));
        }
        i+=length;
    }
    return r;
}
std::string tag(const std::string& n,const std::string& content,const std::string& extra={}){return "<"+n+extra+">"+content+"</"+n+">";}
bool safe_url(std::string_view url){return url.starts_with("https://")||url.starts_with("http://")||url.starts_with("mailto:")||url.starts_with("#");}
struct WebDrawings {
    WebDrawings(const Options& options,std::string_view language):options(options),language(language) {}

    const Options& options;
    std::string_view language;
    std::set<std::string> anchors;
    std::size_t next_clip=0;
    std::map<std::string,typography::Font> fonts;

    void collect_anchors(const DocumentNode&);
    std::string svg(const graphics::Drawing&);
    void write_label(std::string&,const graphics::Text&);
};
std::string children(const DocumentNode& n,WebDrawings& drawings,bool math);
std::string html_node(const DocumentNode& n,WebDrawings& drawings,bool math=false){
    auto k=n.kind;
    if(k=="text")return math?tag("mtext",xml(n.text)):xml(n.text);
    if(k=="drawing")return drawings.svg(drawing_from_node(n));
    if(k=="label")return "<span id=\""+xml(n.text)+"\"></span>";
    if(k=="ref")return tag("a",xml(n.text)," href=\"#"+xml(n.tags.at("target"))+"\"");
    if(k=="break")return "<br/>";
    if(k=="pagebreak")return "<div class=\"pagebreak\"></div>";
    if(k=="math"||k=="displaymath"){
        std::string anchors;
        auto visit=[&](auto&& self,const DocumentNode& node)->void{
            if(auto it=node.tags.find("math-anchors");it!=node.tags.end()){
                std::istringstream labels(it->second);std::string id;
                while(labels>>id)anchors+="<span id=\""+xml(id)+"\"></span>";
            }
            for(const auto& child:node.children)self(self,child);
        };
        visit(visit,n);return anchors+postscript::math::mathml(math_formula(n));
    }
    if(k=="href"||k=="url"){auto url=plain_text(n.children[0]);auto body=k=="href"?html_node(n.children[1],drawings):xml(url);return safe_url(url)?tag("a",body," href=\""+xml(url)+"\""):body;}
    if(k=="footnote")return tag("span"," ("+children(n,drawings,false)+")"," class=\"footnote\"");
    if(k=="cite")return "["+children(n,drawings,false)+"]";
    if(k=="mono")return tag("code",children(n,drawings,false));
    if(k=="underline")return tag("span",children(n,drawings,false)," class=\"underline\"");
    if(k=="center"||k=="titleblock")return tag("div",children(n,drawings,false)," class=\""+k+"\"");
    if(k=="toc"){std::string s="<nav aria-label=\"Contents\"><h2>Contents</h2><ol>";for(auto&e:n.children)s+="<li><a href=\"#heading-"+xml(e.tags.at("number"))+"\">"+xml(e.tags.at("number")+" "+e.text)+"</a></li>";return s+"</ol></nav>";}
    if(k=="document"||k=="group")return children(n,drawings,false);
    if(k=="h1"||k=="h2"||k=="h3"){auto num=n.tags.find("number"),id=n.tags.find("id");return tag(k,(num==n.tags.end()?"":xml(num->second)+" ")+children(n,drawings,false),id==n.tags.end()?"":" id=\""+xml(id->second)+"\"");}
    if(k=="strong"||k=="em"||k=="sup"||k=="sub"||k=="p"||k=="ul"||k=="ol"||k=="li"||k=="blockquote")return tag(k,children(n,drawings,false),k=="p"?" dir=\"auto\"":"");
    if(k=="sqrt"||k=="frac")return tag("span",xml(plain_text(n)));
    throw std::runtime_error("no HTML renderer for node "+k);
}
std::string children(const DocumentNode& n,WebDrawings& drawings,bool math){
    std::string s;
    for(auto& c:n.children)s+=html_node(c,drawings,math);
 return s;
}
std::string html(const Document& d,const Options& options,bool xhtml){
    WebDrawings drawings(options,d.language);
    drawings.collect_anchors(d.root);
    return std::string(xhtml?"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n":"<!DOCTYPE html>\n")+"<html"+(xhtml?" xmlns=\"http://www.w3.org/1999/xhtml\"":"")+" lang=\""+xml(d.language)+"\""+(xhtml?" xml:lang=\""+xml(d.language)+"\"":"")+" dir=\"auto\"><head><meta charset=\"utf-8\"/><title>"+xml(d.title)+"</title><style>body{max-width:48rem;margin:auto;padding:2rem;font-family:serif;line-height:1.55}.center,.titleblock{text-align:center}.underline{text-decoration:underline}.pagebreak{break-before:page}blockquote{margin-inline:2rem}code{font-family:monospace}</style></head><body>"+html_node(d.root,drawings)+"</body></html>\n";
}
std::string markdown(const DocumentNode& n){
    auto k=n.kind;
    if(k=="text"||k=="ref")return n.text;
    if(k=="label")return {};
    if(k=="break")return "  \n";
    if(k=="pagebreak")return "\n---\n";
    std::string s;for(auto&c:n.children)s+=markdown(c);
    if(k=="h1"||k=="h2"||k=="h3")return std::string(k[1]-'0','#')+" "+s+"\n\n";
    if(k=="p")return s+"\n\n";
    if(k=="strong")return "**"+s+"**";
    if(k=="em")return "*"+s+"*";
    if(k=="mono")return "`"+s+"`";
    if(k=="li")return "- "+s;
    if(k=="math")return "$"+plain_text(n)+"$";
    if(k=="displaymath")return "$$"+plain_text(n)+"$$\n\n";
    if(k=="frac"||k=="sqrt"||k=="sup"||k=="sub")return plain_text(n);
    if(k=="href")return "["+plain_text(n.children[1])+"]("+plain_text(n.children[0])+")";
    return s;
}
std::string hex16(unsigned v){static constexpr char digits[]="0123456789ABCDEF";std::string s(4,'0');for(int i=3;i>=0;--i){s[i]=digits[v&15];v>>=4;}return s;}
std::string unicode_hex(std::string_view text,bool bom){
    std::string encoded=bom?"FEFF":"";
    for (std::size_t offset=0;offset<text.size();) {
        std::uint32_t scalar;
        std::size_t width;
        if (!mulib_utf8_decode(reinterpret_cast<const unsigned char*>(text.data()+offset),
                               text.size()-offset,&scalar,&width))
            throw std::runtime_error("invalid UTF-8 output");
        if (scalar<=0xffff) encoded+=hex16(scalar);
        else {
            scalar-=0x10000;
            encoded+=hex16(0xd800+(scalar>>10));
            encoded+=hex16(0xdc00+(scalar&0x3ff));
        }
        offset+=width;
    }
    return encoded;
}
std::string number(double v){if(!std::isfinite(v)||std::abs(v)>1e8)throw std::runtime_error("display coordinate outside supported range");std::ostringstream s;s.imbue(std::locale::classic());s<<std::fixed<<std::setprecision(6)<<v;return s.str();}
std::string point(double x,double y){return number(x)+" "+number(y)+" ";}

enum class DrawingFormat { pdf, postscript, svg };

void drawing_path(std::string& out, const graphics::Path& path, DrawingFormat format) {
    using namespace graphics;
    const bool pdf=format==DrawingFormat::pdf, svg=format==DrawingFormat::svg;
    if (format==DrawingFormat::postscript) out+="newpath\n";
    auto command=[&](char svg_code, const char* pdf_code, const char* ps_code,
                     const std::string& coordinates) {
        if (svg) {
            out+=svg_code;
            out+=coordinates;
        } else {
            out+=coordinates;
            out+=pdf?pdf_code:ps_code;
        }
    };
    for (const auto& segment : path.segments) {
        if (const auto* move=std::get_if<MoveTo>(&segment)) {
            command('M',"m\n","moveto\n",point(move->point.x,move->point.y));
        } else if (const auto* line=std::get_if<LineTo>(&segment)) {
            command('L',"l\n","lineto\n",point(line->point.x,line->point.y));
        } else if (const auto* cubic=std::get_if<CubicTo>(&segment)) {
            command('C',"c\n","curveto\n",point(cubic->first.x,cubic->first.y)
                +point(cubic->second.x,cubic->second.y)+point(cubic->end.x,cubic->end.y));
        } else {
            command('Z',"h\n","closepath\n",{});
        }
    }
}

std::string drawing_color(graphics::Color color) {
    return point(color.red,color.green)+number(color.blue)+" ";
}

template<class ShowText>
void write_drawing(std::string& out, const PlacedDrawing& placed,
                   DrawingFormat format, const ShowText& show_text) {
    using namespace graphics;
    const auto& drawing=placed.drawing;
    drawing.validate();
    if (drawing.width==0 || drawing.height+drawing.depth==0) return;
    const bool pdf=format==DrawingFormat::pdf;
    const auto save=pdf?"q\n":"gsave\n";
    const auto restore=pdf?"Q\n":"grestore\n";
    auto clip=[&](FillRule rule) {
        const bool even_odd=rule==FillRule::even_odd;
        if (pdf) out+=even_odd?"W* n\n":"W n\n";
        else out+=even_odd?"eoclip newpath\n":"clip newpath\n";
    };
    out+=save;
    if (pdf) out+="1 0 0 1 "+point(placed.x,placed.y)+"cm\n";
    else out+=point(placed.x,placed.y)+"translate\n";
    drawing_path(out,Path::rectangle(0,-drawing.depth,drawing.width,drawing.height+drawing.depth),format);
    clip(FillRule::nonzero);
    for (const auto& operation : drawing.operations) {
        if (const auto* paint=std::get_if<Paint>(&operation)) {
            drawing_path(out,paint->path,format);
            const bool even_odd=paint->rule==FillRule::even_odd;
            if (pdf) {
                if (paint->fill) out+=drawing_color(*paint->fill)+"rg\n";
                if (paint->stroke)
                    out+=drawing_color(paint->stroke->color)+"RG "+number(paint->stroke->width)+" w "
                         +number(paint->stroke->miter_limit)+" M\n";
                if (paint->fill && paint->stroke) out+=even_odd?"B*\n":"B\n";
                else if (paint->fill) out+=even_odd?"f*\n":"f\n";
                else out+="S\n";
            } else {
                if (paint->fill) {
                    if (paint->stroke) out+=save;
                    out+=drawing_color(*paint->fill)+"setrgbcolor ";
                    out+=even_odd?"eofill\n":"fill\n";
                    if (paint->stroke) out+=restore;
                }
                if (paint->stroke)
                    out+=drawing_color(paint->stroke->color)+"setrgbcolor "
                         +number(paint->stroke->width)+" setlinewidth "
                         +number(paint->stroke->miter_limit)+" setmiterlimit stroke\n";
            }
        } else if (const auto* clipping=std::get_if<Clip>(&operation)) {
            drawing_path(out,clipping->path,format);
            clip(clipping->rule);
        } else if (std::holds_alternative<Save>(operation)) {
            out+=save;
        } else if (std::holds_alternative<Restore>(operation)) {
            out+=restore;
        } else if (const auto* matrix=std::get_if<Transform>(&operation)) {
            const auto coefficients=point(matrix->a,matrix->b)+point(matrix->c,matrix->d)+point(matrix->e,matrix->f);
            out+=pdf?coefficients+"cm\n":"["+coefficients+"] concat\n";
        } else if (const auto* label=std::get_if<Text>(&operation)) {
            if (label->text.empty()) continue;
            out+=drawing_color(label->color)+(pdf?"rg\n":"setrgbcolor\n");
            show_text(*label);
        }
    }
    out+=restore;
}

std::string ref(size_t n){return std::to_string(n)+" 0 R";}
struct PDF {
    std::vector<std::string> objects;
    size_t add(std::string s={}){objects.push_back(std::move(s));return objects.size();}
    void set(size_t i,std::string s){objects.at(i-1)=std::move(s);}
    size_t stream(std::string data,std::string extra={}){return add("<< /Length "+std::to_string(data.size())+extra+" >>\nstream\n"+data+"\nendstream");}
    std::string finish(size_t root,size_t info){
        std::vector<mulib_typecore_slice_t> slices;for(auto& o:objects)slices.push_back({reinterpret_cast<const unsigned char*>(o.data()),o.size()});
        mulib_typecore_buf_t out{};if(!mulib_pdfstructure_write(slices.data(),slices.size(),root,info,&out))throw std::runtime_error("PDF assembly failed");
        struct Cleanup{mulib_typecore_buf_t*p;~Cleanup(){mulib_typecore_free(p);}} cleanup{&out};
        return std::string(reinterpret_cast<const char*>(out.data),out.size);
    }
};
std::string read_font(const std::string& p){
    std::ifstream in(p,std::ios::binary|std::ios::ate);if(!in)throw std::runtime_error("unable to read font "+p);
    auto n=in.tellg();if(n<=0||n>32*1024*1024)throw std::runtime_error("font file size outside limits");std::string s(size_t(n),'\0');in.seekg(0);if(!in.read(s.data(),n))throw std::runtime_error("font read failed");return s;
}
struct FontData {
    size_t resource=0,object=0;
    std::map<std::pair<unsigned,std::string>,unsigned> ids;
    std::vector<std::pair<unsigned,std::string>> codes{{0,{}}};
    unsigned cid(const Glyph& g){auto key=std::make_pair(g.id,g.logical);auto p=ids.find(key);if(p!=ids.end())return p->second;if(g.id>65535||codes.size()>=65536)throw std::runtime_error("PDF CID limit");auto id=unsigned(codes.size());ids.emplace(key,id);codes.push_back(std::move(key));return id;}
};
std::string embed_font(PDF& p,const std::string& path,FontData& d){
    auto raw=read_font(path);mulib_sfnt_font_t sf{};mulib_typecore_slice_t glyf{},os2{},head{},hhea{};uint16_t upem=0;
    if(!mulib_sfnt_open(&sf,raw.data(),raw.size())||!mulib_sfnt_table(&sf,"glyf",&glyf)||!mulib_sfnt_units_per_em(&sf,&upem))throw std::runtime_error("PDF currently requires a standalone TrueType outline font: "+path);
    uint16_t fsType=0;if(mulib_sfnt_table(&sf,"OS/2",&os2)&&mulib_typecore_read16be(os2,8,&fsType)&&(fsType&0x202))throw std::runtime_error("font embedding prohibited by OS/2 fsType");
    std::string name="QuoinFont"+std::to_string(d.resource);
    mulib_typecore_slice_t hmtx{};
    uint16_t nmetrics=0;
    if(!mulib_sfnt_table(&sf,"head",&head)||!mulib_sfnt_table(&sf,"hhea",&hhea)||
       !mulib_sfnt_table(&sf,"hmtx",&hmtx)||!mulib_typecore_read16be(hhea,34,&nmetrics)||!nmetrics)
        throw std::runtime_error("TrueType horizontal metrics missing");
    auto metric=[&](mulib_typecore_slice_t t,size_t at){uint16_t value=0;if(!mulib_typecore_read16be(t,at,&value))throw std::runtime_error("truncated TrueType metric");return int(std::lround(double(static_cast<int16_t>(value))*1000/upem));};
    std::string bbox;for(size_t at:{36u,38u,40u,42u})bbox+=std::to_string(metric(head,at))+" ";
    auto ascent=metric(hhea,4),descent=metric(hhea,6);
    std::string widths="[0 [";
    for(auto& code:d.codes){uint16_t width=0;if(!mulib_typecore_read16be(hmtx,4*std::min<unsigned>(code.first,nmetrics-1),&width))throw std::runtime_error("truncated glyph advance");widths+=std::to_string(int(std::lround(double(width)*1000/upem)))+" ";}
    widths+="]]";
    auto file=p.stream(std::move(raw)," /Length1 "+std::to_string(sf.data.size));
    auto descriptor=p.add("<< /Type /FontDescriptor /FontName /"+name+" /Flags 4 /FontBBox ["+bbox+"] /ItalicAngle 0 /Ascent "+std::to_string(ascent)+" /Descent "+std::to_string(descent)+" /CapHeight "+std::to_string(ascent)+" /StemV 80 /FontFile2 "+ref(file)+" >>");
    std::string cidmap;for(auto& code:d.codes){cidmap+=char(code.first>>8);cidmap+=char(code.first&255);}
    auto mapping=p.stream(std::move(cidmap));
    auto descendant=p.add("<< /Type /Font /Subtype /CIDFontType2 /BaseFont /"+name+" /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor "+ref(descriptor)+" /W "+widths+" /CIDToGIDMap "+ref(mapping)+" >>");
    std::string cmap="/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n/CMapName /QuoinUCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
    std::vector<std::string> mappings;for(size_t i=1;i<d.codes.size();++i)if(!d.codes[i].second.empty())mappings.push_back("<"+hex16(unsigned(i))+"> <"+unicode_hex(d.codes[i].second,false)+">\n");
    for(size_t i=0;i<mappings.size();i+=100){size_t n=std::min<size_t>(100,mappings.size()-i);cmap+=std::to_string(n)+" beginbfchar\n";for(size_t j=0;j<n;++j)cmap+=mappings[i+j];cmap+="endbfchar\n";}
    cmap+="endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    auto unicode=p.stream(std::move(cmap));p.set(d.object,"<< /Type /Font /Subtype /Type0 /BaseFont /"+name+" /Encoding /Identity-H /DescendantFonts ["+ref(descendant)+"] /ToUnicode "+ref(unicode)+" >>");return name;
}
std::string pdf(const Document& doc,const DisplayIR& display,const Options& options){
    PDF p;size_t catalog=p.add(),pages=p.add(),structure=p.add(),document=p.add(),parent_tree=p.add();
    std::map<std::string,FontData> fonts;
    std::vector<size_t> page_ids;
    std::string document_children,parent_nums;
    struct StructElement{size_t object,parent;std::string role,children;};
    std::vector<StructElement> elements;
    std::map<size_t,size_t> semantic; // display semantic ID -> element index
    size_t active_list=0;
    auto create=[&](size_t parent,std::string role){
        auto id=p.add();elements.push_back({id,parent,std::move(role),{}});
        return elements.size()-1;
    };
    auto append_ref=[&](std::string& list,size_t id){list+=ref(id)+" ";};
    auto element_for=[&](const DisplayLine& line)->size_t{
        if(line.semantic_id)if(auto it=semantic.find(line.semantic_id);it!=semantic.end())return it->second;
        // A conservative standard-role vocabulary. Blocks without known
        // roles remain paragraphs, not fabricated headings or links.
        auto role=line.semantic_role;
        if(role!="H1"&&role!="H2"&&role!="H3"&&role!="LI"&&role!="BlockQuote"&&role!="Formula"&&role!="Note")role="P";
        size_t index;
        if(role=="LI"){
            if(!active_list){
                auto list=create(document,"L");active_list=elements[list].object;append_ref(document_children,active_list);
            }
            auto list_it=std::find_if(elements.begin(),elements.end(),[&](const auto& e){return e.object==active_list;});
            auto list_index=static_cast<size_t>(list_it-elements.begin());
            auto item=create(active_list,"LI");append_ref(elements[list_index].children,elements[item].object);
            index=create(elements[item].object,"LBody");append_ref(elements[item].children,elements[index].object);
        }else{
            active_list=0;index=create(document,role);append_ref(document_children,elements[index].object);
        }
        if(line.semantic_id)semantic.emplace(line.semantic_id,index);
        return index;
    };
    for(auto& page:display.pages){
        std::string content,resources,parents;
        std::map<size_t,size_t> page_fonts;
        const size_t page_id=p.add(),page_index=page_ids.size();page_ids.push_back(page_id);
        auto show_run=[&](const GlyphRun& run, double x, double y){
            auto [it,inserted]=fonts.try_emplace(run.font_path);auto& f=it->second;if(inserted){f.resource=fonts.size();f.object=p.add();}
            page_fonts[f.resource]=f.object;
            content+="BT /F"+std::to_string(f.resource)+" "+number(run.size)+" Tf\n";
            for(auto&g:run.glyphs)content+=number(g.scale_x)+" 0 0 "+number(g.scale_y)+" "+point(x+g.x,y+g.y)+"Tm <"+hex16(f.cid(g))+"> Tj\n";
            content+="ET\n";
        };
        auto show_label=[&](const graphics::Text& label) {
            content+="/Span << /ActualText <"+unicode_hex(label.text,true)+"> >> BDC\n";
            for (const auto& run : shape_drawing_text(label.text,label.size,doc.language,options))
                show_run(run,label.origin.x,label.origin.y);
            content+="EMC\n";
        };
        size_t mcid=0;
        for(auto& l:page.lines){
            auto index=element_for(l);auto& tag=elements[index];
            auto marked_content=[&] {
                const auto id=std::to_string(mcid++);
                tag.children+="<< /Type /MCR /Pg "+ref(page_id)+" /MCID "+id+" >> ";
                append_ref(parents,tag.object);
                return "/Span << /MCID "+id;
            };
            // The structure role lives in StructElem/ParentTree. Use a
            // neutral inline marked-content tag for each line's ActualText:
            // paragraph tags inside a single show sequence can make text
            // extractors insert spaces in a contextual Arabic glyph cluster.
            content+=marked_content()+" /ActualText <"+unicode_hex(l.logical_text,true)+"> >> BDC\n";
            for(const auto& run:l.runs)show_run(run,0,0);
            for(auto& r:l.rules)content+=number(r.x)+" "+number(r.y)+" "+number(r.width)+" "+number(r.height)+" re f\n";
            content+="EMC\n";
            for (const auto& placed : l.drawings) {
                content+=marked_content()+" >> BDC\n";
                write_drawing(content,placed,DrawingFormat::pdf,show_label);
                content+="EMC\n";
            }
        }
        parent_nums+=std::to_string(page_index)+" ["+parents+"] ";
        for(auto& [resource,obj]:page_fonts)resources+=" /F"+std::to_string(resource)+" "+ref(obj);
        auto stream=p.stream(std::move(content));
        p.set(page_id,"<< /Type /Page /Parent "+ref(pages)+" /StructParents "+std::to_string(page_index)+" /Tabs /S /MediaBox [0 0 "+number(page.width)+" "+number(page.height)+"] /Resources << /Font <<"+resources+" >> >> /Contents "+ref(stream)+" >>");
    }
    for(auto& [path,d]:fonts)embed_font(p,path,d);
    for(const auto& e:elements)p.set(e.object,"<< /Type /StructElem /S /"+e.role+" /P "+ref(e.parent)+" /K ["+e.children+"] >>");
    p.set(document,"<< /Type /StructElem /S /Document /P "+ref(structure)+" /K ["+document_children+"] >>");
    p.set(parent_tree,"<< /Nums ["+parent_nums+"] >>");
    p.set(structure,"<< /Type /StructTreeRoot /K ["+ref(document)+"] /ParentTree "+ref(parent_tree)+" /ParentTreeNextKey "+std::to_string(page_ids.size())+" >>");
    std::string kids;for(auto id:page_ids)kids+=ref(id)+" ";
    p.set(pages,"<< /Type /Pages /Count "+std::to_string(page_ids.size())+" /Kids ["+kids+"] >>");
    p.set(catalog,"<< /Type /Catalog /Pages "+ref(pages)+" /StructTreeRoot "+ref(structure)+" /MarkInfo << /Marked true >> /Lang <"+unicode_hex(doc.language,true)+"> >>");
    auto info=p.add("<< /Title <"+unicode_hex(doc.title,true)+"> /Author <"+unicode_hex(doc.author,true)+"> /Producer (Quoinstone) >>");
    return p.finish(catalog,info);
}
std::string epub(const Document& d,const Options& options){
    mulib_zip_writer_t writer{};struct Cleanup{mulib_zip_writer_t*p;~Cleanup(){mulib_zip_writer_free(p);}} cleanup{&writer};
    auto add=[&](const char* path,std::string_view s,unsigned method){if(mulib_zip_add(&writer,path,s.data(),s.size(),method)!=MULIB_ZIP_OK)throw std::runtime_error("EPUB archive write failed");};
    add("mimetype","application/epub+zip",0);
    add("META-INF/container.xml","<?xml version=\"1.0\"?><container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles><rootfile full-path=\"EPUB/package.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>",8);
    auto body=html(d,options,true);uint64_t id=14695981039346656037ull;for(unsigned char c:body){id^=c;id*=1099511628211ull;}
    std::string properties;
    if (body.find("<math")!=body.npos) properties="mathml";
    if (body.find("<svg ")!=body.npos) properties+=properties.empty()?"svg":" svg";
    if (!properties.empty()) properties=" properties=\""+properties+"\"";
    std::string opf="<?xml version=\"1.0\" encoding=\"UTF-8\"?><package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\"><metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:identifier id=\"id\">urn:quoinstone:"+std::to_string(id)+"</dc:identifier><dc:title>"+xml(d.title)+"</dc:title><dc:language>"+xml(d.language)+"</dc:language><dc:creator>"+xml(d.author)+"</dc:creator><meta property=\"dcterms:modified\">2000-01-01T00:00:00Z</meta></metadata><manifest><item id=\"document\" href=\"document.xhtml\" media-type=\"application/xhtml+xml\""+properties+"/><item id=\"nav\" href=\"nav.xhtml\" media-type=\"application/xhtml+xml\" properties=\"nav\"/></manifest><spine><itemref idref=\"document\"/></spine></package>";
    std::string nav="<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\" lang=\""+xml(d.language)+"\" xml:lang=\""+xml(d.language)+"\"><head><title>Contents</title></head><body><nav epub:type=\"toc\" aria-label=\"Contents\"><h1>Contents</h1><ol>";
    size_t count=0;auto walk=[&](auto&&self,const DocumentNode& n)->void{
        if(n.kind=="h1"||n.kind=="h2"||n.kind=="h3"){
            auto id=n.tags.find("id");
            if(id!=n.tags.end()){
                std::string label;auto number=n.tags.find("number");
                if(number!=n.tags.end()&&!number->second.empty())label=number->second+" ";
                for(auto& child:n.children)label+=plain_text(child);
                nav+="<li><a href=\"document.xhtml#"+xml(id->second)+"\">"+xml(label)+"</a></li>";++count;
            }
        }
        for(auto&c:n.children)self(self,c);
    };walk(walk,d.root);
    if(!count)nav+="<li><a href=\"document.xhtml\">"+xml(d.title)+"</a></li>";
    nav+="</ol></nav></body></html>";
    add("EPUB/package.opf",opf,8);add("EPUB/nav.xhtml",nav,8);add("EPUB/document.xhtml",body,8);
    if(mulib_zip_finish(&writer)!=MULIB_ZIP_OK)throw std::runtime_error("EPUB finalization failed");
    return std::string(reinterpret_cast<const char*>(writer.bytes.data),writer.bytes.length);
}
graphics::Path glyph_outline(hb_font_t* font,unsigned glyph){
    static const auto draw=[] {
        using Draw=std::unique_ptr<hb_draw_funcs_t,decltype(&hb_draw_funcs_destroy)>;
        Draw funcs(hb_draw_funcs_create(),hb_draw_funcs_destroy);
        hb_draw_funcs_set_move_to_func(funcs.get(),
            [](hb_draw_funcs_t*,void* data,hb_draw_state_t*,float x,float y,void*){
                static_cast<graphics::Path*>(data)->move_to(x,y);
            },nullptr,nullptr);
        hb_draw_funcs_set_line_to_func(funcs.get(),
            [](hb_draw_funcs_t*,void* data,hb_draw_state_t*,float x,float y,void*){
                static_cast<graphics::Path*>(data)->line_to(x,y);
            },nullptr,nullptr);
        hb_draw_funcs_set_cubic_to_func(funcs.get(),
            [](hb_draw_funcs_t*,void* data,hb_draw_state_t*,float ax,float ay,float bx,float by,float x,float y,void*){
                static_cast<graphics::Path*>(data)->cubic_to(ax,ay,bx,by,x,y);
            },nullptr,nullptr);
        hb_draw_funcs_set_close_path_func(funcs.get(),
            [](hb_draw_funcs_t*,void* data,hb_draw_state_t*,void*){
                static_cast<graphics::Path*>(data)->close();
            },nullptr,nullptr);
        hb_draw_funcs_make_immutable(funcs.get());
        return funcs;
    }();
    graphics::Path result;
    hb_font_draw_glyph(font,glyph,draw.get(),&result);
    return result;
}

void WebDrawings::collect_anchors(const DocumentNode& node) {
    if (node.kind=="label") anchors.insert(node.text);
    if (auto id=node.tags.find("id");id!=node.tags.end()) anchors.insert(id->second);
    if (auto list=node.tags.find("math-anchors");list!=node.tags.end()) {
        std::istringstream labels(list->second);
        for (std::string id;labels>>id;) anchors.insert(id);
    }
    for (const auto& child : node.children) collect_anchors(child);
}

std::string svg_color(graphics::Color color) {
    return "rgb("+number(100*color.red)+"%,"+number(100*color.green)+"%,"
        +number(100*color.blue)+"%)";
}

void WebDrawings::write_label(std::string& body,const graphics::Text& label) {
    if (label.text.empty()) return;
    body+="<g role=\"img\" fill=\""+svg_color(label.color)+"\" aria-label=\""+xml(label.text)+"\">";
    for (const auto& run : shape_drawing_text(label.text,label.size,language,options)) {
        auto it=fonts.find(run.font_path);
        if (it==fonts.end()) {
            auto font=typography::open_font(run.font_path.c_str(),0);
            if (!font) throw std::runtime_error("invalid SVG font");
            it=fonts.emplace(run.font_path,std::move(font)).first;
        }
        auto* font=it->second.get();
        const auto units=hb_face_get_upem(hb_font_get_face(font));
        if (!units) throw std::runtime_error("invalid SVG font scale");
        for (const auto& glyph : run.glyphs) {
            const auto path=glyph_outline(font,glyph.id);
            if (path.segments.empty()) continue;
            body+="<path transform=\"translate("+point(label.origin.x+glyph.x,label.origin.y+glyph.y)
                +") scale("+point(run.size/units*glyph.scale_x,run.size/units*glyph.scale_y)+")\" d=\"";
            drawing_path(body,path,DrawingFormat::svg);
            body+="\"/>";
        }
    }
    body+="</g>";
}

std::string WebDrawings::svg(const graphics::Drawing& drawing) {
    using namespace graphics;
    const auto width=number(drawing.width), height=number(drawing.height+drawing.depth);
    std::string root="<svg xmlns=\"http://www.w3.org/2000/svg\" width=\""+width
        +"pt\" height=\""+height+"pt\" viewBox=\"0 "+number(-drawing.height)+" "
        +width+" "+height+"\" overflow=\"hidden\" style=\"vertical-align:"
        +number(-drawing.depth)+"pt\">";
    if (drawing.width==0 || drawing.height+drawing.depth==0) return root+"</svg>";

    std::string defs, body="<g transform=\"scale(1 -1)\">";
    std::vector<std::size_t> saves;
    std::size_t groups=0;
    // Nest clip/transform groups in operation order. A restore closes
    // only the groups opened since its matching save.
    auto close_groups=[&](std::size_t count) {
        for (;groups>count;--groups) body+="</g>";
    };
    for (const auto& operation : drawing.operations) {
        if (const auto* paint=std::get_if<Paint>(&operation)) {
            body+="<path d=\"";
            drawing_path(body,paint->path,DrawingFormat::svg);
            body+="\" fill=\""+(paint->fill?svg_color(*paint->fill):"none")+"\"";
            if (paint->rule==FillRule::even_odd) body+=" fill-rule=\"evenodd\"";
            if (paint->stroke) {
                const auto& stroke=*paint->stroke;
                body+=" stroke=\""+svg_color(stroke.color)+"\" stroke-miterlimit=\""+number(stroke.miter_limit)+"\"";
                if (stroke.width==0) body+=" stroke-width=\"1\" vector-effect=\"non-scaling-stroke\"";
                else body+=" stroke-width=\""+number(stroke.width)+"\"";
            }
            body+="/>";
        } else if (const auto* clipping=std::get_if<Clip>(&operation)) {
            std::string id;
            do { id="quoinstone-clip-"+std::to_string(++next_clip); } while (anchors.contains(id));
            defs+="<clipPath id=\""+id+"\"><path d=\"";
            drawing_path(defs,clipping->path,DrawingFormat::svg);
            defs+=clipping->rule==FillRule::even_odd?"\" clip-rule=\"evenodd\"/></clipPath>":"\"/></clipPath>";
            body+="<g clip-path=\"url(#"+id+")\">";
            ++groups;
        } else if (std::holds_alternative<Save>(operation)) {
            saves.push_back(groups);
        } else if (std::holds_alternative<Restore>(operation)) {
            close_groups(saves.back());
            saves.pop_back();
        } else if (const auto* matrix=std::get_if<Transform>(&operation)) {
            body+="<g transform=\"matrix("+point(matrix->a,matrix->b)+point(matrix->c,matrix->d)
                +point(matrix->e,matrix->f)+")\">";
            ++groups;
        } else if (const auto* label=std::get_if<Text>(&operation)) {
            write_label(body,*label);
        }
    }
    close_groups(0);
    if (!defs.empty()) root+="<defs>"+defs+"</defs>";
    return root+body+"</g></svg>";
}

std::string render_ps(const Document& doc,const DisplayIR& display,const Options& options){
    struct Face{typography::Font font{nullptr,hb_font_destroy};unsigned units=0,number=0;std::map<unsigned,std::string> glyphs;};
    std::map<std::string,Face> faces;std::string s="%!PS-Adobe-3.0\n%%Pages: "+std::to_string(display.pages.size())+"\n"+postscript::math::encode_comments(math_formulas(doc.root));
    std::string content;
    auto show_run=[&](const GlyphRun& r,double x,double y){
        auto [it,inserted]=faces.try_emplace(r.font_path);auto& f=it->second;if(inserted){
            f.font=typography::open_font(r.font_path.c_str(),0);
            if(!f.font)throw std::runtime_error("invalid PostScript font");
            f.units=hb_face_get_upem(hb_font_get_face(f.font.get()));
            if(!f.units)throw std::runtime_error("invalid PostScript font scale");
            f.number=unsigned(faces.size());
        }
        for(const auto& g:r.glyphs){
            auto [glyph,added]=f.glyphs.try_emplace(g.id);
            if(added){
                glyph->second="g"+std::to_string(f.number)+"_"+std::to_string(g.id);
                s+="/"+glyph->second+" { ";
                drawing_path(s,glyph_outline(f.font.get(),g.id),DrawingFormat::postscript);
                s+="fill } bind def\n";
            }
            content+="gsave "+point(x+g.x,y+g.y)+"translate "+number(r.size/f.units*g.scale_x)+" "+number(r.size/f.units*g.scale_y)+" scale "+glyph->second+" grestore\n";
        }
    };
    auto show_label=[&](const graphics::Text& label){
        for(const auto& run:shape_drawing_text(label.text,label.size,doc.language,options))
            show_run(run,label.origin.x,label.origin.y);
    };
    size_t index=0;
    for(const auto& p:display.pages){
        ++index;
        content+="%%Page: "+std::to_string(index)+" "+std::to_string(index)+"\n<< /PageSize ["+number(p.width)+" "+number(p.height)+"] >> setpagedevice\n";
        for(const auto& line:p.lines){
            for(const auto& run:line.runs)show_run(run,0,0);
            for(const auto& r:line.rules)
                content+=point(r.x,r.y)+point(r.width,r.height)+"rectfill\n";
            for(const auto& placed:line.drawings)
                write_drawing(content,placed,DrawingFormat::postscript,show_label);
        }
        content+="showpage\n";
    }
    return s+content+"%%EOF\n";
}

std::string render_dvi(const DisplayIR& display) {
    if (display.pages.empty() || (display.pages.size() == 1 && display.pages.front().lines.empty())) return {};
    constexpr unsigned numerator = 25400000, denominator = 473628672, magnification = 1000;
    auto scaled = [](double points) { return static_cast<std::int32_t>(std::lround(points * 65536 * 72.27 / 72)); };
    std::string result;
    auto put = [&](std::uint32_t value, unsigned bytes = 1) {
        while (bytes) result += static_cast<char>(value >> (8 * --bytes));
    };
    auto dimensions = [&] {
        put(numerator, 4);
        put(denominator, 4);
        put(magnification, 4);
    };
    // DVI references TFM fonts by name. Use Computer Modern for the
    // representable repertoire and place clusters at the native layout positions.
    using Font = std::pair<std::int32_t, std::string>;
    std::map<Font, unsigned> fonts;
    auto font_definition = [&](const Font& font, unsigned id) {
        put(244); // fnt_def2
        put(id, 2);
        put(0, 4); // no checksum restriction
        put(font.first, 4);
        put(10 * 65536, 4);
        put(0);
        put(font.second.size());
        result += font.second;
    };
    put(247);
    put(2);
    dimensions();
    put(0);
    std::uint32_t previous = UINT32_MAX;
    unsigned page_number = 0;
    std::int32_t width = 0, height = 0;
    auto at = [&](double x, double y) {
        put(141); // push
        put(146); // right4
        put(scaled(x - 72), 4);
        put(160); // down4
        put(scaled(y - 72), 4);
    };
    for (const auto& page : display.pages) {
        width = std::max(width, scaled(page.width));
        height = std::max(height, scaled(page.height));
        if (result.size() > 0x7fffffff) throw std::length_error("DVI output size limit");
        const auto offset = result.size();
        put(139);
        put(++page_number, 4);
        for (int i = 1; i < 10; ++i) put(0, 4);
        put(previous, 4);
        previous = offset;
        const auto paper = "papersize=" + number(page.width) + "bp," + number(page.height) + "bp";
        put(239);
        put(paper.size());
        result += paper;
        for (const auto& line : page.lines) {
            if(line.has_math)throw std::runtime_error("DVI cannot represent OpenType mathematical glyphs; use PDF or PostScript");
            if (!line.drawings.empty())
                throw std::runtime_error("DVI does not support inline drawings; use PDF or PostScript");
            for (const auto& run : line.runs) for (const auto& glyph : run.glyphs) {
                if (glyph.logical.empty() || glyph.logical == " ") continue;
                bool typewriter = false;
                for (const unsigned char c : glyph.logical) {
                    if (c < 33 || c > 126) throw std::runtime_error("DVI text outside the supported ASCII repertoire; use PDF or PostScript");
                    if (std::string_view("\"<>\\_{}|~").find(c) != std::string_view::npos) typewriter = true;
                }
                const Font font{scaled(run.size), typewriter ? "cmtt10" : "cmr10"};
                const auto [entry, added] = fonts.try_emplace(font, fonts.size());
                if (added) {
                    if (entry->second > 65535) throw std::length_error("DVI font limit");
                    font_definition(font, entry->second);
                }
                put(236); // fnt2
                put(entry->second, 2);
                at(glyph.x, page.height - glyph.y);
                result += glyph.logical;
                put(142);
            }
            for (const auto& rule : line.rules) {
                at(rule.x, page.height - rule.y);
                put(137); // put_rule
                put(scaled(rule.height), 4);
                put(scaled(rule.width), 4);
                put(142);
            }
        }
        put(140);
    }
    if (result.size() > 0x7fffffff) throw std::length_error("DVI output size limit");
    const auto postamble = result.size();
    put(248);
    put(previous, 4);
    dimensions();
    put(height, 4);
    put(width, 4);
    put(1, 2); // maximum stack depth
    put(page_number, 2);
    for (const auto& [font, id] : fonts) font_definition(font, id);
    put(249);
    put(postamble, 4);
    put(2);
    for (int i = 0; i < 4; ++i) put(223);
    while (result.size() % 4 != 0) put(223);
    return result;
}
}
std::string plain_text(const DocumentNode& n){
    auto k=n.kind;
    if(k=="text"||k=="ref"||k=="tocentry")return n.text;
    if(k=="label")return {};
    if(k=="break"||k=="pagebreak")return "\n";
    if(k=="math"||k=="displaymath")return postscript::math::linear(math_formula(n));
    if(k=="frac"&&n.children.size()==2)return "("+plain_text(n.children[0])+")/("+plain_text(n.children[1])+")";
    if(k=="href"&&n.children.size()==2)return plain_text(n.children[1]);
    std::string s;for(auto&c:n.children)s+=plain_text(c);
    if(k=="sqrt")return "√("+s+")";
    if(k=="sup")return "^"+s;
    if(k=="sub")return "_"+s;
    if(k=="p"||k=="h1"||k=="h2"||k=="h3"||k=="li")return s+"\n";
    return s;
}
std::string render(const Document& d,const Options& options,size_t* pages){
    if(pages)*pages=0;
    if(options.output_provider&&options.format!=Format::tex_format){
        std::size_t count=0;
        auto bytes=options.output_provider(d,options,&count);
        if(count>options.max_pages||count>4096)throw std::runtime_error("output provider page count outside limits");
        if(pages)*pages=count;
        return bytes;
    }
    switch(options.format){
        case Format::html:return html(d,options,false);case Format::xhtml:return html(d,options,true);case Format::epub:return epub(d,options);
        case Format::text:return plain_text(d.root);case Format::markdown:return markdown(d.root);case Format::docir:return firestone::front::serialize(d.root);case Format::mathml:return postscript::math::mathml_document(math_formulas(d.root));
        case Format::pdf: case Format::postscript: case Format::dvi: {
            auto display=layout(d,options);
            if(pages)*pages=display.pages.size();
            if (options.format == Format::dvi) return render_dvi(display);
            return options.format==Format::pdf?pdf(d,display,options):render_ps(d,display,options);
        }
        case Format::tex_format:
            throw std::invalid_argument("a format dump requires a live compilation");
    }
    throw std::invalid_argument("format");
}
std::string format_name(Format f){switch(f){case Format::pdf:return "pdf";case Format::html:return "html";case Format::xhtml:return "xhtml";case Format::epub:return "epub";case Format::postscript:return "ps";case Format::markdown:return "md";case Format::text:return "txt";case Format::docir:return "docir";case Format::mathml:return "mml";case Format::dvi:return "dvi";case Format::tex_format:return "fmt";}throw std::invalid_argument("format");}
Format parse_format(std::string_view s){if(s=="pdf")return Format::pdf;if(s=="html")return Format::html;if(s=="xhtml")return Format::xhtml;if(s=="epub")return Format::epub;if(s=="ps"||s=="postscript")return Format::postscript;if(s=="md"||s=="markdown")return Format::markdown;if(s=="txt"||s=="text")return Format::text;if(s=="docir")return Format::docir;if(s=="mathml"||s=="mml")return Format::mathml;if(s=="dvi")return Format::dvi;if(s=="fmt")return Format::tex_format;throw std::invalid_argument("unknown output format "+std::string(s));}
}
