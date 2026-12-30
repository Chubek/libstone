#pragma once
#include "Flow.hpp"

namespace press {
// Tropical costs with +infinity represented explicitly, not a large number.
struct Cost{
    std::optional<Q> finite;
    static Cost infinity(){return {};}
    static Cost of(Q q){require(q>=Q(0),"negative cost");return {q};}
};
inline Cost choice(Cost a,Cost b){
    if(!a.finite)return b;
    if(!b.finite)return a;
    return Cost::of(min(*a.finite,*b.finite));
}
inline Cost compose(Cost a,Cost b){return a.finite&&b.finite?Cost::of(*a.finite+*b.finite):Cost::infinity();}

enum class Align{Start,Center,End};
struct Column{
    Dim minimum;
    std::optional<Dim> maximum;
    Q stretch;
    Align align=Align::Start;
};
struct Grid{
    std::vector<Column> columns;
    std::vector<std::vector<Box>> rows;
    Dim column_gap,row_gap;
};
struct GridLayout{Box box;std::vector<Dim> widths,baselines;};
// Shared-width constraints for rectangular, non-spanning tables.
inline std::optional<GridLayout> align_grid(const Grid& g,std::optional<Dim> target={},Limits l={}){
    require(g.column_gap>=Q(0)&&g.row_gap>=Q(0),"negative grid gap");
    bounded(g.columns.size()<=l.items&&g.rows.size()<=l.items,"grid size limit");
    if(g.columns.empty()){require(g.rows.empty(),"grid has no columns");if(target&&*target!=Q(0))return std::nullopt;return GridLayout{};}
    bounded(g.rows.size()<=l.work/g.columns.size(),"grid cell limit");
    GridLayout r;
    for(auto& col:g.columns){
        require(col.minimum>=Q(0)&&col.stretch>=Q(0)&&(!col.maximum||*col.maximum>=col.minimum),"invalid column constraint");
        r.widths.push_back(col.minimum);
    }
    for(auto& row:g.rows){
        require(row.size()==g.columns.size(),"grid row arity");
        for(std::size_t j=0;j<row.size();++j){row[j].validate(l);r.widths[j]=max(r.widths[j],row[j].width);}
    }
    Q natural=g.column_gap*Q(static_cast<std::int64_t>(g.columns.size()-1));
    for(std::size_t j=0;j<r.widths.size();++j){
        auto cap=g.columns[j].maximum;if(cap&&r.widths[j]>*cap)return std::nullopt;
        natural+=r.widths[j];
    }
    Q remaining=target.value_or(natural)-natural;
    if(remaining<Q(0))return std::nullopt;
    // Weighted water filling, freezing columns at their upper bounds.
    for(std::size_t pass=0;remaining>Q(0)&&pass<=g.columns.size();++pass){
        Q total;
        for(std::size_t j=0;j<r.widths.size();++j){
            auto& col=g.columns[j];if(!col.maximum||r.widths[j]<*col.maximum)total+=col.stretch;
        }
        if(total==Q(0))return std::nullopt;
        auto delta=remaining;Q used;
        for(std::size_t j=0;j<r.widths.size();++j){
            auto& col=g.columns[j];if(col.maximum&&r.widths[j]>=*col.maximum)continue;
            auto share=delta*col.stretch/total;
            if(col.maximum)share=min(share,*col.maximum-r.widths[j]);
            r.widths[j]+=share;used+=share;
        }remaining=remaining-used;
    }
    if(remaining!=Q(0))return std::nullopt;
    r.box.width=target.value_or(natural);
    Q top;
    for(auto& row:g.rows){
        Q h,d;
        for(auto& b:row){h=max(h,b.height);d=max(d,b.depth);}
        auto y=top-h;r.baselines.push_back(y);Q x;
        for(std::size_t j=0;j<row.size();++j){
            auto slack=r.widths[j]-row[j].width;
            auto a=g.columns[j].align;
            auto left=a==Align::Center?slack/Q(2):a==Align::End?slack:Q(0);
            place(r.box,row[j],{x+left,y},l);x+=r.widths[j]+g.column_gap;
        }
        top=y-d-g.row_gap;
    }
    r.box.depth=g.rows.empty()?Q(0):-top-g.row_gap;
    r.box.validate(l);return r;
}

struct PageTemplate{
    Dim width,height,left,right,top,bottom;
};
struct Page{Box canvas;Fragment body;};
struct Document{Block flow;PageTemplate page;};
inline std::optional<std::vector<Page>> paginate(const Document& d,FlowPolicy p={},Limits l={}){
    const auto& t=d.page;
    require(t.width>=Q(0)&&t.height>=Q(0)&&t.left>=Q(0)&&t.right>=Q(0)&&t.top>=Q(0)&&t.bottom>=Q(0),"invalid page template");
    auto w=t.width-t.left-t.right,h=t.height-t.top-t.bottom;
    require(w>=Q(0)&&h>=Q(0),"page margins exceed page");
    p.packing.reference=Reference::Top;p.max_cross=w;p.ragged_all=true;
    auto flow=solve(d.flow,h,p,l);if(!flow)return std::nullopt;
    std::vector<Page> r;
    for(auto& f:flow->fragments){
        Box canvas{t.width,0,t.height,{},{}};
        // Top of body is at -top; negative kern can protrude above the
        // reference point, so align the logical upper extent explicitly.
        place(canvas,f.box,{t.left,-t.top-f.box.height},l);canvas.validate(l);
        r.push_back({std::move(canvas),std::move(f)});
    }return r;
}
}
