#include <Weighstone/CCINT.hpp>
#include <iostream>
#include <stdexcept>
using namespace weighstone::ccint;
#define CHECK(...) do{if(!(__VA_ARGS__))throw std::runtime_error(std::string("extended analysis:")+std::to_string(__LINE__)+": " #__VA_ARGS__);}while(false)
static void relational(){
    DifferenceBounds d({"x","y"});d.constrain("x","y",2).constrain("y","",3).constrain("","y",0);
    CHECK(d.implies("x","",5)&&d.range("y")==Interval(0,3));
    auto forgotten=d.forget("x");CHECK(forgotten.range("x")==Interval{}&&forgotten.range("y")==Interval(0,3));
    auto contradiction=d;contradiction.constrain("","x",-6);CHECK(contradiction.empty());
    DifferenceBounds a({"x","y"});a.constrain("x","",7);CHECK(d.join(a).implies("x","",7));
    CHECK(d.meet(a).implies("x","",5));
    Octagon o({"x","y"});o.constrain("x",1,"y",1,3).lower("y",1);
    CHECK(o.implies("x",1,"x",1,4)&&o.range("x").upper()==2);
    auto inconsistent=o;inconsistent.lower("x",3);CHECK(inconsistent.empty());
    Octagon half({"x","y"});half.constrain("x",1,"y",-1,0).constrain("x",-1,"y",1,0)
        .constrain("x",1,"y",1,1).constrain("x",-1,"y",-1,-1);
    CHECK(half.empty());
    CHECK(o.join(inconsistent).implies("x",1,"x",1,4));
    CHECK(o.forget("x").range("x")==Interval{}&&o.forget("x").range("y").lower()==1);
    auto x=LinearExpr::variable("x"),y=LinearExpr::variable("y");
    AffineEqualities p({"x","y"}),q({"x","y"});p.add(x,1).add(y,2);q.add(x,2).add(y,3);
    auto joined=p.join(q);CHECK(joined.implies(y-x,1)&&!joined.implies(x,1));
    CHECK(p.meet(q).empty());CHECK(!joined.forget("x").implies(y-x,1));
    AffineEqualities relation({"x","y"});relation.add(x.scale(2)-y,0).add(x,3);CHECK(relation.implies(y,6));
    auto assigned=relation.assign("x",x.scale(2)+LinearExpr(1));
    CHECK(assigned.implies(x,7)&&assigned.implies(y,6));
    auto copied=joined.assign("x",y+LinearExpr(2));CHECK(copied.implies(x-y,2)&&!copied.implies(y-x,1));

}
static void lattice(){
    // Exhaustive small 2x2 matrices: transform identity, unimodularity,
    // positive diagonal divisibility, HNF echelon and exact known solutions.
    for(int a=-2;a<=2;++a)for(int b=-2;b<=2;++b)for(int c=-2;c<=2;++c)for(int d=-2;d<=2;++d){
        IntegerRows original{{a,b},{c,d}};
        auto smith=smith_normal_form(original);
        CHECK(smith.status==LatticeStatus::complete);
        CHECK(multiply_matrices(multiply_matrices(smith.left,original),smith.right)==smith.diagonal);
        CHECK(abs(IntegerMatrix(smith.left).determinant())==1&&abs(IntegerMatrix(smith.right).determinant())==1);
        CHECK(smith.diagonal[0][1]==0&&smith.diagonal[1][0]==0&&smith.diagonal[0][0]>=0&&smith.diagonal[1][1]>=0);
        if(smith.rank==2)CHECK(smith.diagonal[1][1]%smith.diagonal[0][0]==0);
        CHECK(smith.rank==(a*d-b*c!=0?2u:(a||b||c||d?1u:0u)));
        auto hermite=row_hermite_normal_form(original);
        CHECK(hermite.status==LatticeStatus::complete&&multiply_matrices(hermite.left,original)==hermite.form);
        CHECK(abs(IntegerMatrix(hermite.left).determinant())==1&&hermite.rank==smith.rank);
        if(hermite.rank==2)CHECK(hermite.form[1][0]==0&&hermite.form[0][0]>0&&hermite.form[1][1]>0&&
                                  hermite.form[0][1]>=0&&hermite.form[0][1]<hermite.form[1][1]);
        std::vector<BigInt> rhs{a+2*b,c+2*d};auto solved=solve_integer_system(original,rhs);
        CHECK(solved.status==IntegerSystemStatus::solved);
        const auto&x=solved.particular;CHECK(a*x[0]+b*x[1]==rhs[0]&&c*x[0]+d*x[1]==rhs[1]);
        for(const auto&v:solved.kernel_basis)CHECK(a*v[0]+b*v[1]==0&&c*v[0]+d*v[1]==0);
        CHECK(solved.kernel_basis.size()==2-smith.rank);
    }
    IntegerRows rect{{4,6,8},{2,10,14}};auto form=smith_normal_form(rect);
    CHECK(form.status==LatticeStatus::complete&&multiply_matrices(multiply_matrices(form.left,rect),form.right)==form.diagonal);
    CHECK(form.diagonal[1][1]%form.diagonal[0][0]==0);
    CHECK(solve_integer_system({{2}}, {1}).status==IntegerSystemStatus::inconsistent);
    CHECK(solve_integer_system({{0,0}}, {1}).status==IntegerSystemStatus::inconsistent);
    CHECK(solve_integer_system({}, {}, {}, 3).kernel_basis.size()==3);
    CHECK(smith_normal_form({{1}}, {0,10,100}).status==LatticeStatus::limit);
}
static void projection_proof(){
    auto x=LinearExpr::variable("x"),y=LinearExpr::variable("y");
    Polyhedron domain({"x","y"});domain.add({x.scale(2)-y,Relation::equal,0}).add({y,Relation::greater_equal,0}).add({y,Relation::less_equal,4});
    auto projection=project_integer(domain,{"x"});CHECK(projection.domain&&!projection.exact);
    auto finite=project_finite(domain,{"x"});CHECK(finite.complete.is_proven()&&finite.points.size()==3);
    CHECK(finite.points[0].at("y")==0&&finite.points[1].at("y")==2&&finite.points[2].at("y")==4);
    auto unit=project_integer(domain,{"y"});CHECK(unit.domain&&unit.exact);
    CHECK(unit.domain->contains({{"x",2}})&&!unit.domain->contains({{"x",3}}));
    CHECK(!project_integer(domain,{"x"},{100,0}).domain);
    Polyhedron p({"x","y"});p.add({x-y,Relation::equal,0}).add({x,Relation::greater_equal,0}).add({x,Relation::less_equal,3});
    LinearConstraint claim{y,Relation::less_equal,3};
    CHECK(prove_universal(p,claim).status==ProofStatus::Proven);
    auto certificate=certify_universal(p,claim);CHECK(certificate&&verify_certificate(p,claim,*certificate));
    certificate->negated_branches[0].multipliers[0]=-1;CHECK(!verify_certificate(p,claim,*certificate));
    auto refuted=prove_universal(p,{y,Relation::less_equal,1});CHECK(refuted.status==ProofStatus::Refuted&&refuted.witness);
    CHECK(verify_counterexample(p,{y,Relation::less_equal,1},*refuted.witness));
    CHECK(prove_affine_equivalence(p,x,y).status==ProofStatus::Proven);
    auto empty=p;empty.add({x,Relation::greater_equal,4});CHECK(prove_universal(empty,claim).status==ProofStatus::Unreachable);
    // A witness must satisfy the original integer domain, not only a
    // rational/convex projection.
    CHECK(integer_witness(domain).has_value());
    auto unsat=certify_unsat(empty);CHECK(unsat&&verify_unsat_certificate(empty,*unsat));
    CHECK(!certify_unsat(empty,{100,0}));
    // Projection oracle over all small integer linear inequalities. Exact
    // projections must match enumeration, approximate ones must enclose it.
    for(int a=-2;a<=2;++a)for(int b=-2;b<=2;++b)for(int c=-2;c<=2;++c){
        Polyhedron original({"x","y"});original.add({x,Relation::greater_equal,-2}).add({x,Relation::less_equal,2})
          .add({y,Relation::greater_equal,-2}).add({y,Relation::less_equal,2})
          .add({x.scale(a)+y.scale(b),Relation::less_equal,c});
        auto projected=project_integer(original,{"x"});CHECK(projected.domain);
        auto exact=project_finite(original,{"x"});CHECK(exact.complete.is_proven());
        for(int v=-2;v<=2;++v){
            IntegerPoint point{{"y",v}};bool expected=false;
            for(int u=-2;u<=2;++u)expected|=original.contains({{"x",u},{"y",v}});
            CHECK((std::find(exact.points.begin(),exact.points.end(),point)!=exact.points.end())==expected);
            CHECK(!expected||projected.domain->contains(point));
            if(projected.exact)CHECK(projected.domain->contains(point)==expected);
        }
    }

}
static void quantified(){
    auto x=LinearExpr::variable("x"),y=LinearExpr::variable("y");
    auto body=PresburgerFormula::linear({y-x,Relation::equal,1});
    auto yes=PresburgerFormula::quantified("x",Interval(0,3),PresburgerFormula::quantified("y",Interval(0,4),body),true);
    auto no=PresburgerFormula::quantified("x",Interval(0,3),PresburgerFormula::quantified("y",Interval(0,3),body),true);
    CHECK(decide_presburger(yes).truth==Truth::True&&decide_presburger(no).truth==Truth::False);
    CHECK(decide_presburger(yes,{}, {1,8}).truth==Truth::Unknown);
    CHECK(decide_presburger(PresburgerFormula::divisible(x,2),{{"x",-4}}).truth==Truth::True);
    auto unbounded=PresburgerFormula::quantified("x",Interval{},PresburgerFormula::divisible(x,2));
    CHECK(decide_presburger(unbounded).truth==Truth::True);
    auto periodic=PresburgerFormula::all({PresburgerFormula::linear({x,Relation::greater_equal,7}),PresburgerFormula::divisible(x-LinearExpr(1),5)});
    CHECK(decide_presburger(PresburgerFormula::quantified("x",Interval{},periodic)).truth==Truth::True);
    CHECK(decide_presburger(PresburgerFormula::quantified("x",Interval::upper_bounded(6),periodic)).truth==Truth::False);
    auto impossible=PresburgerFormula::all({PresburgerFormula::divisible(x,2),PresburgerFormula::divisible(x-LinearExpr(1),2)});
    CHECK(decide_presburger(PresburgerFormula::quantified("x",Interval{},impossible)).truth==Truth::False);
    CHECK(decide_presburger(PresburgerFormula::quantified("x",Interval{},PresburgerFormula::any({
        PresburgerFormula::divisible(x,2),PresburgerFormula::divisible(x-LinearExpr(1),2)}),true)).truth==Truth::True);
    auto nested=PresburgerFormula::quantified("x",Interval{},PresburgerFormula::quantified("y",Interval{},body));
    CHECK(decide_presburger(nested).truth==Truth::Unknown);
    CHECK(decide_presburger(nested,{}, {},[](const auto&,const auto&){return Truth::True;}).truth==Truth::True);
    Polyhedron lattice({"x","y"});lattice.add({x.scale(6)+y.scale(10),Relation::equal,14});
    auto witness=decide_affine_exists(lattice);CHECK(witness.truth==Truth::True&&witness.witness&&lattice.contains(*witness.witness));
    Polyhedron feasible({"x"});feasible.add({x,Relation::greater_equal,5}).add({x,Relation::less_equal,5});
    CHECK(decide_affine_exists(feasible).truth==Truth::True);
    feasible.add({x,Relation::less_equal,3});CHECK(decide_affine_exists(feasible).truth==Truth::False);
}
static void schedules(){
    auto i=LinearExpr::variable("i"),j=LinearExpr::variable("j"),n=LinearExpr::variable("n");
    ParametricPolyhedron param({"i"},{"n"});param.add({n,Relation::greater_equal,1}).add({i,Relation::greater_equal,0}).add({i-n,Relation::less_equal,-1});
    auto instance=param.instantiate({{"n",4}});CHECK(instance.integer_points().points.size()==4);
    CHECK(param.feasible_parameters().exact&&param.feasible_parameters().domain->contains({{"n",3}}));
    CHECK(!param.feasible_parameters().domain->contains({{"n",0}}));
    CHECK(prove_index_bounds(param.joint(),AffineMap({"i","n"},{i}),{n}).status==ProofStatus::Proven);
    CHECK(prove_byte_bounds(param.joint(),i.scale(4),LinearExpr(4),n.scale(4)).status==ProofStatus::Proven);
    CHECK(prove_index_bounds(instance,AffineMap({"i"},{i}),{LinearExpr(2)}).status==ProofStatus::Refuted);
    auto domain=LoopNest({"i","j"},{{0,3},{0,3}}).domain();
    auto independent=build_dependence_relations(domain,{{"A",AffineMap({"i","j"},{i,j}),true}});
    CHECK(independent.complete.is_proven()&&prove_independent(independent).status==ProofStatus::Proven);
    CHECK(prove_parallel_schedule_axis(independent,{AffineMap({"i","j"},{j,i})},0).status==ProofStatus::Proven);
    // Write A[i,j] before reading A[i-1,j]. Carried by i, independent in j.
    auto dependences=build_dependence_relations(domain,{{"A",AffineMap({"i","j"},{i,j}),true},
        {"A",AffineMap({"i","j"},{i-LinearExpr(1),j}),false}});
    CHECK(dependences.complete.is_proven()&&prove_independent(dependences).status==ProofStatus::Refuted);
    std::vector<AffineMap> identity{AffineMap({"i","j"},{i,j}),AffineMap({"i","j"},{i,j})};
    CHECK(prove_schedule_legal(dependences,identity).status==ProofStatus::Proven);
    CHECK(prove_parallel_schedule_axis(dependences,identity,0).status==ProofStatus::Refuted);
    CHECK(prove_parallel_schedule_axis(dependences,identity,1).status==ProofStatus::Proven);
    std::vector<AffineMap> reversed{AffineMap({"i","j"},{-i,j}),AffineMap({"i","j"},{-i,j})};
    CHECK(prove_schedule_legal(dependences,reversed).status==ProofStatus::Refuted);
    auto unknown=build_dependence_relations(domain,{{"",AffineMap({"i","j"},{i,j}),true}});
    CHECK(!unknown.complete.is_proven()&&unknown.relations.empty()&&prove_independent(unknown).status==ProofStatus::Unknown);
    CHECK(!build_dependence_relations(domain,{{"A",AffineMap({"i","j"},{i,j}),true}},{{100,100},0,100}).complete.is_proven());
}
int main(){try{relational();lattice();projection_proof();quantified();schedules();std::cout<<"Extended numerical analysis checks passed\n";}
catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
