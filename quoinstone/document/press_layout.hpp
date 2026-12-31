#pragma once
#include "tex_layout.hpp"
#include "../press-algebra/include/press/Sequence.hpp"
#ifdef QUOINSTONE_PRESS_CERTIFICATES
#include "../press-algebra/include/press/Wire.hpp"
#endif
#include <functional>
namespace quoinstone::document::press_layout {
// HarfBuzz and OpenType positions are binary floating-point big points.
// Quantize the aggregate packing problem to micro-big-points at the boundary.
inline press::Q exact(double value){
    if(!std::isfinite(value)||std::abs(value)>1e8)throw std::runtime_error("Press dimension outside model bounds");
    return press::Q(std::llround(value*1000000.0));
}
inline double real(const press::Q& v){
    return std::stod(v.numerator().to_string())/std::stod(v.denominator().to_string());
}
struct Packing {
    std::vector<press::Atom> atoms;
    press::PackPolicy policy;
    std::optional<press::Fit> witness;
    texlayout::Fit fit;
};
inline Packing pack(double width,const texlayout::Flex& f,bool ragged){
    Packing p;
    press::Glue g;g.natural=exact(f.natural);
    for(unsigned i=0;i<4;i++){g.stretch[i]=exact(f.stretch[i]);g.shrink[i]=exact(f.shrink[i]);}
    p.atoms.push_back(g);p.policy.limit_stretch=false;
    auto target=exact(width),delta=target-g.natural;
    // TeX allows an underfull box without glue, and a ragged line intentionally
    // packs to its natural width. Certify the natural pack in those cases.
    bool no_stretch=true;for(auto& x:g.stretch)if(x>press::Q(0))no_stretch=false;
    bool natural=delta>press::Q(0)&&(ragged||no_stretch);
    p.witness=press::fit(p.atoms,press::Axis::Inline,natural?g.natural:target,p.policy);
    if(!p.witness)return p;
    if(natural){p.fit=ragged?texlayout::Fit{true,0,0,1,0}:texlayout::Fit{true,0,0,3,10000};return p;}
    auto& w=*p.witness;
    double ratio=real(w.ratio);
    if(!std::isfinite(ratio))throw std::runtime_error("Press ratio outside floating display range");
    unsigned order=w.order<0?0:static_cast<unsigned>(w.order);
    unsigned fitness=order?1:ratio<-.5?0:ratio<=.5?1:ratio<=1?2:3;
    auto abs=std::min(5.0,std::abs(ratio));
    p.fit={true,ratio,order,fitness,order?0.0:std::min(10000.0,100*abs*abs*abs)};
    return p;
}
inline void verify(const Packing& p,bool certified,const std::function<void(std::string_view)>& sink={}){
    if(!p.witness||!press::verify_fit(p.atoms,press::Axis::Inline,*p.witness,p.policy))
        throw std::runtime_error("Press packing replay failed");
    if(certified){
#ifdef QUOINSTONE_PRESS_CERTIFICATES
        auto proof=press::proof::certify(p.atoms,press::Axis::Inline,*p.witness,p.policy);
        if(!press::proof::replay(p.atoms,press::Axis::Inline,*p.witness,proof,p.policy))
            throw std::runtime_error("Press certificate replay failed");
        if(sink){
            // Include the complete aggregate input model with each length-delimited proof.
            const auto& g=std::get<press::Glue>(p.atoms.front());
            std::string record="QPF1\n"+g.natural.str()+"\n"+p.witness->target.str()+"\n";
            for(const auto& v:g.stretch)record+=v.str()+"\n";
            for(const auto& v:g.shrink)record+=v.str()+"\n";
            auto wire=press::proof::encode(proof);
            record+=std::to_string(wire.size())+"\n"+wire;
            sink(record);
        }
#else
        (void)sink;
        throw std::runtime_error("certified layout requires QUOINSTONE_PRESS_CERTIFICATES");
#endif
    }
}
}
