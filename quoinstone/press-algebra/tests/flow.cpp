#include <press/Press.hpp>
#include <random>
#include <iostream>
using namespace press;
#define CHECK(x) do { if(!(x))throw std::runtime_error("check failed: " #x); }while(false)
// Independent exhaustive oracle for the rigid, ragged, glue-break subset.
// It enumerates masks and derives the objective without calling solve/fit.
std::optional<Q> oracle(const std::vector<int>& widths,int gap,int target){
    std::optional<Q> best;
    for(unsigned mask=0;mask<(1U<<(widths.size()-1));++mask){
        int line=0;unsigned count=0;bool valid=true;
        for(std::size_t i=0;i<widths.size();++i){
            line+=widths[i];if(line>target){valid=false;break;}
            if(i+1==widths.size()||(mask&(1U<<i))){++count;line=0;}else line+=gap;
        }
        if(valid&&(!best||Q(count)<*best))best=Q(count);
    }return best;
}
int main(){
    auto a=glyph("A","A",6,4,1,Rect{0,-1,6,4});
    auto hy=glyph("-","",1,2,0,Rect{0,0,1,2});
    Glue g{1,{1,0,0,0},{1,0,0,0}};
    Inline s{{a,g,a,g,a}};
    FlowPolicy p;p.ragged_all=true;
    auto result=solve(s,13,p);CHECK(result&&result->fragments.size()==2);
    CHECK(verify_layout(s,13,*result,p)&&verify_optimum(s,13,*result,p));
    auto evidence=proof::certify(s,13,*result,p);CHECK(proof::replay(s,13,*result,evidence,p));
    auto corrupt=*result;corrupt.fragments[0].box.width+=1;CHECK(!verify_layout(s,13,corrupt,p));
    auto other=*result;
    other.cost+=1;CHECK(!verify_layout(s,13,other,p));
    auto forced=solve(Inline{{a,Penalty{Break::Required,0,false},a}},20,p);
    CHECK(forced&&forced->fragments.size()==2);
    auto tail=solve(Inline{{a,Penalty{Break::Required,0,false}}},20,p);
    CHECK(tail&&tail->fragments.size()==1);
    CHECK(verify_layout(Inline{{a,Penalty{Break::Required,0,false}}},20,*tail,p));
    auto forbid=solve(Inline{{a,Penalty{Break::Forbidden,0,false},a}},6,p);CHECK(!forbid);
    auto disc=Discretionary{{Kern{1}},{hy},{},Penalty{Break::Allowed,2,true}};
    Inline with_disc{{a,disc,a}};
    auto dv=solve(with_disc,7,p);CHECK(dv&&dv->fragments.size()==2&&dv->fragments[0].box.marks.size()==2);
    CHECK(dv->fragments[0].box.marks[1].id=="-"&&verify_layout(with_disc,7,*dv,p));
    CHECK(!solve(Inline{{a}},5,p));
    auto empty=solve(Inline{},10,p);CHECK(empty&&empty->fragments.empty()&&verify_layout(Inline{},10,*empty,p));
    Limits low;low.work=1;bool limited=false;try{(void)solve(s,13,p,low);}catch(const Exhausted&){limited=true;}CHECK(limited);
    std::mt19937 rng(44);unsigned checks=0;
    for(int k=0;k<300;++k){
        std::vector<int> w;Inline x;int count=1+int(rng()%7),gap=int(rng()%3),target=1+int(rng()%20);
        for(int i=0;i<count;++i){int v=1+int(rng()%8);w.push_back(v);if(i)x.items.push_back(Glue{gap,{},{}});x.items.push_back(glyph("w","w",v,1,0,{}));}
        auto expected=oracle(w,gap,target);auto got=solve(x,target,p);
        CHECK(bool(expected)==bool(got));if(got){CHECK(got->cost==*expected&&verify_layout(x,target,*got,p));}++checks;
    }
    Document doc{Block{{a,Penalty{},a,Penalty{},a}},{20,13,2,2,1,1}};
    auto pages=paginate(doc);CHECK(pages&&pages->size()==2&&(*pages)[0].canvas.depth==Q(13));
    Grid grid{{Column{0,Q(9),1,Align::Center},Column{0,{},1,Align::End}},{{a,a},{a,a}},1,2};
    auto tab=align_grid(grid,Q(20));CHECK(tab&&tab->widths==std::vector<Q>({9,10})&&tab->box.depth==Q(12));
    CHECK(!align_grid(grid,Q(12)));
    CHECK(choice(Cost::infinity(),Cost::of(3)).finite==Q(3));
    CHECK(!compose(Cost::infinity(),Cost::of(2)).finite);
    std::cout<<"flow: "<<checks<<" exhaustive-oracle comparisons; breaks, layout proofs, grids and pages passed\n";
}
