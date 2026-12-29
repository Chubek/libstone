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
        b.metrics.ascent=std::max(b.metrics.ascent,std::max(a,d));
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
    qm::Box shape(std::string_view text,double size,bool italic)const{
        qm::Box b;if(text.empty())return b;
        std::vector<uint32_t> cps;std::string shaped;std::vector<std::pair<unsigned,std::string>> source;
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
        hb_buffer_guess_segment_properties(buf.get());
        if(!hb_shape_full(font_,buf.get(),nullptr,0,nullptr)||!hb_buffer_allocation_successful(buf.get()))throw std::runtime_error("math shaping failed");
        unsigned count=0;auto infos=hb_buffer_get_glyph_infos(buf.get(),&count);auto pos=hb_buffer_get_glyph_positions(buf.get(),nullptr);
        if(count>65536)throw std::runtime_error("math glyph count limit");
        std::vector<unsigned> cluster;for(unsigned i=0;i<count;++i)cluster.push_back(infos[i].cluster);
        cluster.push_back(unsigned(shaped.size()));std::sort(cluster.begin(),cluster.end());cluster.erase(std::unique(cluster.begin(),cluster.end()),cluster.end());
        double x=0,min_x=0,k=size/1000.;unsigned previous=~0u;
        for(unsigned i=0;i<count;++i){
            auto id=infos[i].codepoint;auto at=infos[i].cluster;if(!id||at>=shaped.size())throw std::runtime_error("math font lacks glyph for "+std::string(text));
            std::string logical;if(at!=previous){auto next=*std::upper_bound(cluster.begin(),cluster.end(),at);for(auto& part:source)if(part.first>=at&&part.first<next)logical+=part.second;}previous=at;
            auto gx=x+pos[i].x_offset*k,gy=pos[i].y_offset*k,advance=pos[i].x_advance*k;
            hb_glyph_extents_t ext{};if(hb_font_get_glyph_extents(font_,id,&ext))min_x=std::min(min_x,gx+std::min(ext.x_bearing,ext.x_bearing+ext.width)*k);
            b.glyphs.push_back({id,std::move(logical),gx,gy,size,advance});ink(b,id,gx,gy,size);x+=advance;
        }
        if(min_x<0){for(auto& g:b.glyphs)g.x-=min_x;b.metrics.width-=min_x;x-=min_x;}
        b.metrics.width=std::max(b.metrics.width,x);
        if(count==1)single_metadata(b,infos[0].codepoint,size,b.glyphs[0].x);
        return b;
    }
    qm::FontServices services()const{
        qm::FontServices s;s.parameters=parameters_;
        s.glyphs=[this](std::string_view text,double size,bool italic){return shape(text,size,italic);};
        s.kern=[this](uint32_t glyph,double size,qm::KernCorner corner,double height){
            const hb_ot_math_kern_t corners[]{HB_OT_MATH_KERN_TOP_RIGHT,HB_OT_MATH_KERN_TOP_LEFT,HB_OT_MATH_KERN_BOTTOM_RIGHT,HB_OT_MATH_KERN_BOTTOM_LEFT};
            return hb_ot_math_get_glyph_kerning(font_,glyph,corners[static_cast<unsigned>(corner)],hb_position_t(std::clamp(height*1000./size,-1000000.,1000000.)))*size/1000.;
        };
        return s;
    }
};
}
