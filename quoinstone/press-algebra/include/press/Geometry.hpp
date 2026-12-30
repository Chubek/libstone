#pragma once
#include "Quantity.hpp"
#include <optional>
#include <vector>

namespace press {
struct Limits{
    std::size_t items=1024,marks=16384,work=2000000,depth=64,bytes=1048576;
};
struct Mark{
    // One shaped glyph/object or rule. id and logical text survive placement.
    std::string id,text;
    Point at;
    std::optional<Rect> ink;
};
inline bool operator==(const Mark&a,const Mark&b){return a.id==b.id&&a.text==b.text&&a.at==b.at&&a.ink==b.ink;}
struct Anchor{std::string name;Point at;};
inline bool operator==(const Anchor&a,const Anchor&b){return a.name==b.name&&a.at==b.at;}
struct Box{
    Dim width,height,depth;
    std::vector<Mark> marks;
    std::vector<Anchor> anchors;
    void validate(Limits l={})const{
        require(height>=Q(0)&&depth>=Q(0),"negative box extent");
        bounded(marks.size()<=l.marks&&anchors.size()<=l.marks,"box size limit");
        std::size_t bytes=0;
        auto consume=[&](std::size_t n){bounded(n<=l.bytes-bytes,"box metadata limit");bytes+=n;};
        for(auto&m:marks){require(!m.ink||m.ink->valid(),"invalid ink rectangle");consume(m.id.size());consume(m.text.size());}
        for(auto&a:anchors)consume(a.name.size());
    }
    std::optional<Rect> ink()const{
        std::optional<Rect> r;
        for(auto&m:marks)if(m.ink){auto z=translate(*m.ink,m.at);r=r?hull(*r,z):z;}
        return r;
    }
};
inline bool operator==(const Box&a,const Box&b){return a.width==b.width&&a.height==b.height&&a.depth==b.depth&&a.marks==b.marks&&a.anchors==b.anchors;}
inline Box glyph(std::string id,std::string text,Dim w,Dim h,Dim d,std::optional<Rect> ink){
    Box b{w,h,d,{{std::move(id),std::move(text),{},std::move(ink)}},{{"baseline",{}}}};
    b.validate();return b;
}
inline Box rule(Dim w,Dim h,Dim d){
    require(w>=Q(0),"negative rule width");
    return glyph("rule","",w,h,d,Rect{0,-d,w,h});
}
inline void place(Box& out,const Box& b,Point at,Limits l={}){
    b.validate(l);
    bounded(out.marks.size()<=l.marks&&b.marks.size()<=l.marks-out.marks.size(),"placement mark limit");
    bounded(out.anchors.size()<=l.marks&&b.anchors.size()<=l.marks-out.anchors.size(),"placement anchor limit");
    for(auto m:b.marks){m.at=m.at+at;out.marks.push_back(std::move(m));}
    for(auto a:b.anchors){a.at=a.at+at;out.anchors.push_back(std::move(a));}
}
// Move content with respect to the reference frame, without changing metrics.
inline Box translate_content(const Box& b,Point at,Limits l={}){
    Box out{b.width,b.height,b.depth,{},{}};place(out,b,at,l);out.validate(l);return out;
}
// Geometric overlay with an explicit reference frame. Paint order is left
// then right; reading order stays logical insertion order.
inline Box overlay(const Box&a,const Box&b,Point at={},Limits l={}){
    require(at.x>=Q(0),"overlay requires nonnegative horizontal placement");
    Box out{max(a.width,at.x+b.width),max(a.height,at.y+b.height),max(a.depth,b.depth-at.y),{},{}};
    place(out,a,{},l);place(out,b,at,l);out.validate(l);return out;
}
inline Box raise(const Box& b,Dim dy,Limits l={}){
    auto out=translate_content(b,{0,dy},l);
    out.height=max(Q(0),b.height+dy);out.depth=max(Q(0),b.depth-dy);
    out.validate(l);return out;
}
}
