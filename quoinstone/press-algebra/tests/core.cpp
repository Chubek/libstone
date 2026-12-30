#include <press/Press.hpp>
#include <iostream>
#define CHECK(x) do { if(!(x))throw std::runtime_error("check failed: " #x); }while(false)
using namespace press;
int main(){
    auto a=glyph("A","A",20,7,2,Rect{-1,-2,21,7});
    auto b=glyph("B","B",30,8,2,Rect{0,-2,30,8});
    auto c=glyph("C","C",20,7,3,Rect{0,-3,20,7});
    Glue g{5,{10,0,0,0},{2,0,0,0}};
    Inline s{{a,g,b,g,c}};
    auto atoms=unbroken(s.items);auto f=fit(atoms,Axis::Inline,Q(100));
    CHECK(f&&f->natural==Q(80)&&f->ratio==Q(1));
    CHECK(f->advances==std::vector<Q>({20,15,30,15,20}));
    auto box=materialize(atoms,Axis::Inline,*f);
    CHECK(box.width==Q(100)&&box.height==Q(8)&&box.depth==Q(3));
    CHECK(box.marks[1].at.x==Q(35)&&box.marks[2].at.x==Q(80));
    CHECK(box.ink()->x0==Q(-1)&&box.ink()->x1==Q(100));
    auto evidence=proof::certify(atoms,Axis::Inline,*f);
    CHECK(proof::replay(atoms,Axis::Inline,*f,evidence));
    auto tamper=*f;tamper.advances[1]+=Q(1);
    CHECK(!verify_fit(atoms,Axis::Inline,tamper));
    CHECK(!proof::replay(atoms,Axis::Inline,tamper,evidence));
    auto forged=evidence;forged.fsp[0]=forged.fsp[1];
    // Both first claims of this fixture happen to be identical (scale=1,
    // ratio denominator=1), so corrupt a non-identical arithmetic claim.
    forged.fsp[2]=evidence.fsp[0];
    CHECK(!proof::replay(atoms,Axis::Inline,*f,forged));
    CHECK(!fit(atoms,Axis::Inline,Q(75)));
    auto shrink=fit(atoms,Axis::Inline,Q(77));
    CHECK(shrink&&shrink->ratio==Q::parse("-3/4"));
    CHECK(proof::replay(atoms,Axis::Inline,*shrink,proof::certify(atoms,Axis::Inline,*shrink)));
    Glue fil{0,{0,1,0,0},{}};auto higher=fit({a,g,fil},Axis::Inline,Q(100));
    CHECK(higher&&higher->order==1&&higher->advances[1]==Q(5)&&higher->advances[2]==Q(75));
    CHECK(proof::replay({a,g,fil},Axis::Inline,*higher,proof::certify({a,g,fil},Axis::Inline,*higher)));
    auto natural=fit({Kern{-3},a},Axis::Inline);CHECK(natural&&natural->target==Q(17));
    CHECK(materialize({Kern{-3},a},Axis::Inline,*natural).marks[0].at.x==Q(-3));
    CHECK(inches(1)==Q::parse("7227/100")&&big_points(72)==inches(1));
    CHECK(Q::parse("100/300")==Q::parse("1/3"));
    CHECK(Q::parse("-1/-2")==Q::parse("1/2"));
    CHECK((Q::parse("123456789012345678901234567890/7")*Q(7)).str()=="123456789012345678901234567890");
    auto ar=raise(a,3);CHECK(ar.height==Q(10)&&ar.depth==Q(0)&&ar.marks[0].at.y==Q(3));
    auto t=translate_content(translate_content(a,{1,2}),{3,5});CHECK(t==translate_content(a,{4,7}));
    CHECK(overlay(a,b).marks[0].id=="A"&&overlay(b,a).marks[0].id=="B");
    auto bb=pack(Block{{a,Kern{5},b}});CHECK(bb&&bb->width==Q(30)&&bb->height+bb->depth==Q(24));
    CHECK(bb->marks[1].at.y==Q(0));
    // Ranked elasticity and exact proof checks across rational target widths.
    for(int k=0;k<=24;++k){
        auto w=Q(80)+Q(Integer(k),Integer(3));auto v=fit(atoms,Axis::Inline,w);
        CHECK(v&&verify_fit(atoms,Axis::Inline,*v));
        CHECK(proof::replay(atoms,Axis::Inline,*v,proof::certify(atoms,Axis::Inline,*v)));
    }
    CHECK(tex::sp(65536)==Q(1));
    CHECK(tex::penalty(10000).kind==Break::Forbidden&&tex::penalty(-10000).kind==Break::Required);
    auto ld=tex::leaders(a,65);CHECK(ld.marks.size()==3&&ld.marks[0].at.x==Q::parse("5/2"));
    CHECK(tex::hbox(s,Q(100))->width==Q(100));
    Machine state;state.assign("x",Q(1));state.begin();state.assign("x",Q(2));
    state.begin();state.assign("x",Q(3),true);state.assign("x",Q(4));state.end();
    CHECK(std::get<Q>(state.registers.at("x"))==Q(3));state.end();
    CHECK(std::get<Q>(state.registers.at("x"))==Q(3));
    state.begin();state.assign("new",std::string("value"));state.end();CHECK(!state.registers.count("new"));
    auto copy=run(state,{[&](Machine& m,Limits l){m.ship(a,l);m.write("log","hello",l);}});
    CHECK(copy.events.size()==2&&state.events.empty());
    bool rejected=false;try{(void)run(state,{[](Machine& m,Limits){m.end();}});}catch(const Error&){rejected=true;}CHECK(rejected);
    std::cout<<"core: rational units, geometry, scope, fit and kernel proof replay passed\n";
}
