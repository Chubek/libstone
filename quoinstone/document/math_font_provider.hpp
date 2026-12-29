#pragma once
#include "../fonts/math_typeset.h"
#include <hb.h>
#include <hb-ot.h>
#include <mulib-sfnt.h>
#include <mulib-utf8.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace quoinstone::document::detail {
namespace qm=postscript::math;
// Owns no font; Fonts keeps the exact HarfBuzz face alive throughout a job.
class MathFont {
    hb_font_t* font_;
    qm::FontParameters parameters_;
    static uint32_t italic_codepoint(uint32_t c){
        if(c>='A'&&c<='Z')return 0x1D434 + c-'A';
        if(c=='h')return 0x210E;
        if(c>='a'&&c<='z')return 0x1D44E + c-'a';
        if(c>=0x391&&c<=0x3A9&&c!=0x3A2)return 0x1D6E2 + c-0x391;
        if(c>=0x3B1&&c<=0x3C9)return 0x1D6FC + c-0x3B1;
        switch(c){case 0x2202:return 0x1D715;case 0x3F5:return 0x1D716;case 0x3D1:return 0x1D717;case 0x3F0:return 0x1D718;case 0x3D5:return 0x1D719;case 0x3F1:return 0x1D71A;case 0x3D6:return 0x1D71B;default:return c;}
    }
    hb_codepoint_t nominal(uint32_t cp)const {
        hb_codepoint_t id=0;if(!hb_font_get_nominal_glyph(font_,cp,&id))return 0;return id;
    }
    void ink(qm::Box& b,hb_codepoint_t glyph,double x,double y,double size)const{
        hb_glyph_extents_t ext{};
        if(!hb_font_get_glyph_extents(font_,glyph,&ext))throw std::runtime_error("missing math glyph extents");
        double k=size/1000.,a=y+ext.y_bearing*k,d=a+ext.height*k;
        auto bottom=std::min(a,d),top=std::max(a,d);
        if(!b.has_ink){b.ink_bottom=bottom;b.ink_top=top;b.has_ink=true;}
        else{b.ink_bottom=std::min(b.ink_bottom,bottom);b.ink_top=std::max(b.ink_top,top);}
        b.metrics.ascent=std::max(b.metrics.ascent,top);
        b.metrics.descent=std::max(b.metrics.descent,-std::min(a,d));
        b.metrics.width=std::max(b.metrics.width,x+std::max(ext.x_bearing,ext.x_bearing+ext.width)*k);
    }
    void single_metadata(qm::Box& b,hb_codepoint_t glyph,double size,double x=0)const{
        b.italic_correction=hb_ot_math_get_glyph_italics_correction(font_,glyph)*size/1000.;
        b.accent_attachment=x+hb_ot_math_get_glyph_top_accent_attachment(font_,glyph)*size/1000.;
        b.has_attachment=true;
    }
public:
    explicit MathFont(hb_font_t* font):font_(font){
        if(!font||!hb_ot_math_has_data(hb_font_get_face(font)))throw std::runtime_error("selected math font has no OpenType MATH table");
        std::unique_ptr<hb_blob_t,decltype(&hb_blob_destroy)> blob(hb_face_reference_blob(hb_font_get_face(font)),hb_blob_destroy);
        unsigned len=0;const char* data=hb_blob_get_data(blob.get(),&len);
        if(!data||len==0||len>32*1024*1024)throw std::runtime_error("invalid math font size");
        std::span<const uint8_t> bytes(reinterpret_cast<const uint8_t*>(data),len);
        mulib_sfnt_font_t sf{};mulib_typecore_slice_t glyf{};
        if(!mulib_sfnt_open(&sf,data,len)||!mulib_sfnt_table(&sf,"glyf",&glyf))
            throw std::runtime_error("math font must be a standalone TrueType outline font");
        quotex::math_font::MathConstants c{};uint16_t units=0;
        auto code=quotex::math_font::read_font(bytes,0,c,units);
        if(code!=quotex::math_font::Result::ok)throw std::runtime_error("invalid or unsupported OpenType MATH constants");
        if(units!=hb_face_get_upem(hb_font_get_face(font)))throw std::runtime_error("math font units mismatch");
        parameters_=quotex::math_font::parameters(c,units);
    }
    bool supports(std::string_view text)const{
        for(size_t i=0;i<text.size();){size_t n=0;uint32_t cp;
            if(!mulib_utf8_decode(reinterpret_cast<const unsigned char*>(text.data()+i),text.size()-i,&cp,&n)||!nominal(cp))return false;
            i+=n;
        }return true;
    }
    qm::Box shape(std::string_view text,double size,bool italic,qm::MathStyle style={})const{
        qm::Box b;if(text.empty())return b;
        std::string shaped;std::vector<std::pair<unsigned,std::string>> source;
        for(size_t i=0;i<text.size();){
            size_t used=0;uint32_t cp=0;
            if(!mulib_utf8_decode(reinterpret_cast<const unsigned char*>(text.data()+i),text.size()-i,&cp,&used))throw std::runtime_error("invalid math UTF-8");
            auto original=std::string(text.substr(i,used));i+=used;
            uint32_t mapped=italic?italic_codepoint(cp):cp;
            if(mapped!=cp&&!nominal(mapped))mapped=cp;
            unsigned char encoded[4];auto n=mulib_utf8_encode(mapped,encoded,sizeof encoded);
            if(!n)throw std::runtime_error("invalid math character");
            source.emplace_back(unsigned(shaped.size()),std::move(original));shaped.append(reinterpret_cast<const char*>(encoded),n);
        }
        std::unique_ptr<hb_buffer_t,decltype(&hb_buffer_destroy)> buf(hb_buffer_create(),hb_buffer_destroy);
        hb_buffer_add_utf8(buf.get(),shaped.data(),int(shaped.size()),0,int(shaped.size()));
        hb_buffer_set_flags(buf.get(),HB_BUFFER_FLAG_DO_NOT_INSERT_DOTTED_CIRCLE);
        // The script-size outlines are GSUB alternates; the MATH scale
        // percentages are still applied separately by the box builder.
        const unsigned alternate=style.level==qm::Style::scriptscript?2u:style.level==qm::Style::script?1u:0u;
        const hb_feature_t script_style{HB_TAG('s','s','t','y'),alternate,HB_FEATURE_GLOBAL_START,HB_FEATURE_GLOBAL_END};
        if(alternate)hb_buffer_set_script(buf.get(),HB_SCRIPT_MATH);
        hb_buffer_guess_segment_properties(buf.get());
        if(!hb_shape_full(font_,buf.get(),alternate?&script_style:nullptr,alternate?1:0,nullptr)||
           !hb_buffer_allocation_successful(buf.get()))throw std::runtime_error("math shaping failed");
        unsigned count=0;auto infos=hb_buffer_get_glyph_infos(buf.get(),&count);auto pos=hb_buffer_get_glyph_positions(buf.get(),nullptr);
        if(count>65536)throw std::runtime_error("math glyph count limit");
        std::vector<unsigned> cluster;for(unsigned i=0;i<count;++i)cluster.push_back(infos[i].cluster);
        cluster.push_back(unsigned(shaped.size()));std::sort(cluster.begin(),cluster.end());cluster.erase(std::unique(cluster.begin(),cluster.end()),cluster.end());
        double x=0,min_x=0,k=size/1000.;unsigned previous=~0u;
        for(unsigned i=0;i<count;++i){
            auto id=infos[i].codepoint;auto at=infos[i].cluster;if(!id||at>=shaped.size())throw std::runtime_error("math font lacks glyph for "+std::string(text));
            std::string logical;if(at!=previous){auto next=*std::upper_bound(cluster.begin(),cluster.end(),at);auto part=std::lower_bound(source.begin(),source.end(),at,[](const auto& a,unsigned value){return a.first<value;});for(;part!=source.end()&&part->first<next;++part)logical+=part->second;}previous=at;
            auto gx=x+pos[i].x_offset*k,gy=pos[i].y_offset*k,advance=pos[i].x_advance*k;
            hb_glyph_extents_t ext{};if(hb_font_get_glyph_extents(font_,id,&ext))min_x=std::min(min_x,gx+std::min(ext.x_bearing,ext.x_bearing+ext.width)*k);
            b.glyphs.push_back({id,std::move(logical),gx,gy,size,advance});ink(b,id,gx,gy,size);x+=advance;
        }
        if(min_x<0){for(auto& g:b.glyphs)g.x-=min_x;b.metrics.width-=min_x;x-=min_x;}
        b.metrics.width=std::max(b.metrics.width,x);
        if(count==1)single_metadata(b,infos[0].codepoint,size,b.glyphs[0].x);
        return b;
    }
    qm::Box glyph(hb_codepoint_t id,std::string logical,double size)const{
        if(!id)throw std::runtime_error("invalid math glyph ID");
        qm::Box b;hb_glyph_extents_t ext{};
        if(!hb_font_get_glyph_extents(font_,id,&ext))throw std::runtime_error("missing stretch glyph bounds");
        double k=size/1000.,left=std::min(0.,std::min(ext.x_bearing,ext.x_bearing+ext.width)*k);
        double advance=hb_font_get_glyph_h_advance(font_,id)*k;
        b.glyphs.push_back({id,std::move(logical),-left,0,size,advance});
        ink(b,id,-left,0,size);b.metrics.width=std::max(b.metrics.width,advance-left);
        single_metadata(b,id,size,-left);return b;
    }
    qm::Box stretch(std::string_view text,double size,double target,bool vertical)const{
        if(!std::isfinite(target)||target<0||target>8192||size<=0)throw std::runtime_error("math stretch extent limit");
        uint32_t cp=0;size_t used=0;if(!mulib_utf8_decode(reinterpret_cast<const unsigned char*>(text.data()),text.size(),&cp,&used)||used!=text.size())
            throw std::runtime_error("stretch requires a single Unicode glyph");
        auto id=nominal(cp);if(!id)throw std::runtime_error("math font lacks stretch glyph "+std::string(text));
        auto natural=glyph(id,std::string(text),size);
        auto extent=[&](const qm::Box& b){return vertical?b.metrics.ascent+b.metrics.descent:b.metrics.width;};
        if(target<=extent(natural))return natural;
        auto dir=vertical?HB_DIRECTION_BTT:HB_DIRECTION_LTR;
        double scale=size/1000.,goal=target/scale;
        unsigned n=0,total=hb_ot_math_get_glyph_variants(font_,id,dir,0,&n,nullptr);
        if(total>512)throw std::runtime_error("math font variant count limit");
        std::vector<hb_ot_math_glyph_variant_t> variants(total);
        n=total;if(total)hb_ot_math_get_glyph_variants(font_,id,dir,0,&n,variants.data());variants.resize(n);
        std::sort(variants.begin(),variants.end(),[](auto a,auto b){return a.advance<b.advance;});
        auto best=natural;
        for(auto v:variants){
            auto box=glyph(v.glyph,std::string(text),size);
            if(extent(box)>=target-1e-6)return box;
            if(extent(box)>extent(best))best=std::move(box);
        }
        // OpenType parts run bottom-to-top or left-to-right. Repeating every
        // extender equally and uniformly reducing connector overlap preserves
        // the font's symmetry. The number of parts and iterations is bounded.
        hb_position_t italics=0;n=0;
        total=hb_ot_math_get_glyph_assembly(font_,id,dir,0,&n,nullptr,&italics);
        if(total>256)throw std::runtime_error("math assembly component limit");
        std::vector<hb_ot_math_glyph_part_t> parts(total);n=total;
        if(total)hb_ot_math_get_glyph_assembly(font_,id,dir,0,&n,parts.data(),&italics);
        parts.resize(n);
        double minimum=hb_ot_math_get_min_connector_overlap(font_,dir);
        bool has_extender=false;
        for(auto p:parts){
            if(!p.glyph||p.full_advance<=0||p.start_connector_length<0||p.end_connector_length<0)
                throw std::runtime_error("malformed math glyph assembly");
            has_extender|=(p.flags&HB_OT_MATH_GLYPH_PART_FLAG_EXTENDER)!=0;
        }
        if(minimum<0)throw std::runtime_error("negative math connector overlap");
        for(unsigned repeat=0;!parts.empty()&&repeat<=512;++repeat){
            std::vector<hb_ot_math_glyph_part_t> expanded;
            for(auto p:parts){
                unsigned count=(p.flags&HB_OT_MATH_GLYPH_PART_FLAG_EXTENDER)?repeat:1;
                if(expanded.size()+count>2048)throw std::runtime_error("math assembly mark limit");
                while(count--)expanded.push_back(p);
            }
            if(expanded.empty())continue;
            double sum=0;for(auto p:expanded)sum+=p.full_advance;
            std::vector<double> max_overlap;bool valid=true;
            for(size_t j=1;j<expanded.size();++j){
                double limit=std::min({expanded[j-1].end_connector_length,expanded[j].start_connector_length,expanded[j-1].full_advance,expanded[j].full_advance});
                if(limit<minimum){valid=false;break;}max_overlap.push_back(limit);
            }
            double longest=sum-double(max_overlap.size())*minimum;
            if(valid&&longest>=goal){
                double shortest=sum;for(auto overlap:max_overlap)shortest-=overlap;
                double wanted=std::max(goal,shortest),expand=wanted-shortest;
                double lo=0,hi=0;for(auto v:max_overlap)hi=std::max(hi,v-minimum);
                for(int step=0;step<40;++step){double mid=(lo+hi)/2,added=0;for(auto v:max_overlap)added+=std::min(mid,v-minimum);if(added<expand)lo=mid;else hi=mid;}
                qm::Box b;double pos=0,left=0,right=0;
                for(size_t j=0;j<expanded.size();++j){
                    auto part=expanded[j];double x=vertical?0:pos*scale,y=vertical?pos*scale:0;
                    hb_glyph_extents_t ext{};if(!hb_font_get_glyph_extents(font_,part.glyph,&ext))throw std::runtime_error("missing math assembly part bounds");
                    left=std::min(left,x+std::min(ext.x_bearing,ext.x_bearing+ext.width)*scale);
                    right=std::max(right,x+std::max(ext.x_bearing,ext.x_bearing+ext.width)*scale);
                    b.glyphs.push_back({part.glyph,j==0?std::string(text):std::string{},x,y,size,hb_font_get_glyph_h_advance(font_,part.glyph)*scale});
                    ink(b,part.glyph,x,y,size);
                    if(j<max_overlap.size())pos+=part.full_advance-std::max(minimum,max_overlap[j]-hi);
                }
                for(auto& g:b.glyphs)g.x-=left;
                b.metrics.width=std::max(right-left,vertical?0.:wanted*scale);
                if(vertical){
                    double bottom=b.ink_bottom,top=b.ink_top;for(auto& g:b.glyphs)g.y-=bottom;
                    b.ink_top=top-bottom;b.ink_bottom=0;b.metrics.ascent=std::max(top-bottom,wanted*scale);b.metrics.descent=0;
                }
                b.italic_correction=italics*scale;b.accent_attachment=b.metrics.width/2;b.has_attachment=true;
                return b;
            }
            if(!has_extender||(!valid&&repeat>=2))break;
        }
        // If a font has no sufficiently large construction, stretch its largest
        // available outline ONLY along the requested axis. Uniform font scaling
        // would make a wide accent disproportionately heavy and tall.
        double old=extent(best),factor=target/old;
        if(old<=0||!std::isfinite(factor)||factor>64)throw std::runtime_error("math font cannot satisfy stretch extent");
        for(auto& g:best.glyphs){
            if(vertical){g.y*=factor;g.scale_y*=factor;}
            else{g.x*=factor;g.advance*=factor;g.scale_x*=factor;}
        }
        if(vertical){best.metrics.ascent*=factor;best.metrics.descent*=factor;best.ink_top*=factor;best.ink_bottom*=factor;}
        else{best.metrics.width*=factor;best.accent_attachment*=factor;best.italic_correction*=factor;}
        return best;
    }
    qm::FontServices services()const{
        qm::FontServices s;s.parameters=parameters_;
        s.glyphs=[this](std::string_view text,double size,bool italic){return shape(text,size,italic);};
        s.styled_glyphs=[this](std::string_view text,double size,bool italic,qm::MathStyle style){return shape(text,size,italic,style);};
        s.stretch=[this](std::string_view text,double size,double extent,bool vertical){return stretch(text,size,extent,vertical);};
        s.kern=[this](uint32_t glyph,double size,qm::KernCorner corner,double height){
            const hb_ot_math_kern_t corners[]{HB_OT_MATH_KERN_TOP_RIGHT,HB_OT_MATH_KERN_TOP_LEFT,HB_OT_MATH_KERN_BOTTOM_RIGHT,HB_OT_MATH_KERN_BOTTOM_LEFT};
            return hb_ot_math_get_glyph_kerning(font_,glyph,corners[static_cast<unsigned>(corner)],hb_position_t(std::clamp(height*1000./size,-1000000.,1000000.)))*size/1000.;
        };
        return s;
    }
};
}
