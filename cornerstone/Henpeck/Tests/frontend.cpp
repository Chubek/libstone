#include "Frontend/Frontend.hpp"
#include "Frontend/Language.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr << "failed " << #x << '\n'; return 1; } } while(false)
int main(){
    using namespace henpeck;
    Workspace w;
    w.load(R"(
theory Logic : HOL {
    theorem identity : forall P:Bool, P -> P
    proof { intro P; intro h; exact h; }
    theorem compose : forall P:Bool, forall Q:Bool, forall R:Bool, (P -> Q) -> (Q -> R) -> P -> R
    proof { intro P; intro Q; intro R; intro pq; intro qr; intro p; apply qr; apply pq; exact p; }
    theorem pair : true && true proof { split; auto; auto; }
    theorem ex : exists x:Nat, x = 1 proof { witness 1; reflexivity; }
    theorem shadow : forall x:Bool, forall x:Bool, x -> x proof { auto; }
    theorem one : forall P:Bool, P -> P proof { exact identity; }
    def twice(n:Nat):Nat = n+n;
    def always(n:Nat):Nat = 0;
    theorem expand : forall n:Nat, twice(n)=n+n proof { auto; }
    theorem constdef : always(3)=0 proof { reflexivity; }
    theorem arith : forall x:Int, x<=3 -> x<=4 proof { intro x; intro h; linarith; }
    theorem bv : forall x:BV8, x*2=shl(x,1) proof { intro x; bv_decide; }
})");
    CHECK(w.session().proofs().size()==10);
    const auto& conversion=w.session().proofs().at("constdef").certificate;
    CHECK(conversion.nodes.front().rule==lp::Rule::Convert);
    auto old=w.session().revision();
    bool rejected=false;
    try{w.load("theory Bad : HOL { sort Abandoned; theorem no : false proof { auto; } }");}
    catch(const std::exception&){rejected=true;}
    CHECK(rejected && w.session().revision()==old && !w.session().theory().sorts().count("Abandoned"));
    w.load("theory Other : HOL { import Logic; sort New; theorem reuse : forall P:Bool, P -> P proof { exact identity; } }");
    CHECK(w.session().proofs().size()==11);
    for(const auto& sample : {"theory Bad : HOL { theorem no : true proof { auto; auto; } }","theory Bad : HOL { theorem no : true + 1 proof { auto; } }","theory Bad : HOL { import Missing; }","theory Bad : DTT { }","theory Bad : HOL {} tail","theory Bad : HOL { axiom A : false; theorem no : false proof { axiom A; } }"}){
        rejected=false;try{w.load(sample);}catch(const std::exception&){rejected=true;}CHECK(rejected);
    }
    Workspace intuitionistic{Session(lp::Logic::IntuitionisticHOL)};
    intuitionistic.load("theory Constructive : IHOL { theorem id : forall x:Bool, x -> x proof { auto; } }");
    rejected=false;try{intuitionistic.load("theory Classical : IHOL { theorem em : forall x:Bool, x || !x proof { intro x; auto; } }");}catch(const std::exception&){rejected=true;}CHECK(rejected);

    w.load(R"(
theory Specialize : HOL {
    import Other;
    theorem keep : forall P:Bool, forall Q:Bool, P -> Q -> P
        proof { intro P; intro Q; intro p; intro q; exact p; }
    theorem partial : (forall Q:Bool, true -> Q -> true)
        proof { exact keep with (true); }
    theorem under_binder : forall n:Nat, (forall x:Nat, forall y:Nat, x=y -> y=x) ->
            forall m:Nat, n=m -> m=n
        proof { intro n; intro h; exact h with (n); }
    theorem local : forall n:Nat, (forall x:Nat, forall y:Nat, x=y -> y=x) -> n=n
        proof { intro n; intro h; apply h with (n,n); reflexivity; }
    theorem function_refl : forall f:Nat -> Nat, forall n:Nat, f(n)=f(n)
        proof { intro f; intro n; reflexivity; }
    theorem at_zero : forall f:Nat -> Nat, f(0)=f(0)
        proof { intro f; exact function_refl with (f,0); }
    theorem ordered : true
        proof { apply keep with (true,1=1); auto; reflexivity; }
}
)");
    w.load(R"(
theory ImportedSpecialization : HOL {
    import Specialize;
    sort Extra;
    theorem from_import : true -> true proof { apply keep with (true,true); auto; }
}
)");
    const auto& imported=w.session().proofs().at("from_import");
    CHECK(imported.certificate.claim==imported.theorem.judgment());
    CHECK(imported.certificate.claim.assumptions.empty());
    CHECK(imported.theorem.dependencies().empty());
    CHECK(imported.theorem.theory_identity()==w.session().theory().identity());
    auto encoded=lp::serialize(imported.certificate);
    auto replay=lp::check_serialized(w.session().theory(),encoded);
    CHECK(replay && replay.theorem->judgment()==imported.certificate.claim);
    CHECK(lp::serialize(lp::deserialize(encoded))==encoded);
    auto tampered=imported.certificate;
    auto specialization=std::find_if(tampered.nodes.begin(),tampered.nodes.end(),
        [](const lp::ProofNode& node){return node.rule==lp::Rule::ForallElim;});
    CHECK(specialization!=tampered.nodes.end());
    specialization->terms[0]=lp::natural(0);
    CHECK(!lp::Kernel().check(w.session().theory(),tampered));

    intuitionistic.load(R"(
theory ConstructiveSpecialization : IHOL {
    import Constructive;
    theorem specialized : true -> true proof { exact id with (true); }
    theorem swap : forall p:Bool, forall q:Bool, (p || q) -> (q || p)
        proof { intro p; intro q; intro h; cases h as side, side;
                right; exact side;
                left; exact side; }
    theorem retain : forall p:Bool, forall q:Bool, p -> (p || q) -> (q || p)
        proof { intro p; intro q; intro p_h; intro disj; cases disj as l, r;
                right; exact l;
                right; exact p_h; }
    theorem nested : forall p:Bool, forall q:Bool, forall r:Bool, ((p || q) || r) -> (p || (q || r))
        proof { intro p; intro q; intro r; intro h; cases h as pq, r_h;
                cases pq as p_h, q_h;
                left; exact p_h;
                right; left; exact q_h;
                right; right; exact r_h; }
}
)");
    CHECK(intuitionistic.session().proofs().at("specialized").theorem.theory_identity()==
          intuitionistic.session().theory().identity());
    const auto& swap=intuitionistic.session().proofs().at("swap");
    const auto encoded_swap=lp::serialize(swap.certificate);
    auto constructive=lp::check_serialized(swap.theory,encoded_swap,{{},false});
    CHECK(constructive && constructive.theorem->judgment()==swap.certificate.claim);
    CHECK(constructive.theorem->dependencies().empty());
    CHECK(!lp::check_serialized(lp::Theory{},encoded_swap));
    auto forged_swap=swap.certificate;
    auto cases=std::find_if(forged_swap.nodes.begin(),forged_swap.nodes.end(),
        [](const lp::ProofNode& node){return node.rule==lp::Rule::OrElim;});
    CHECK(cases!=forged_swap.nodes.end());
    std::swap(cases->premises[1],cases->premises[2]);
    CHECK(!lp::Kernel().check(swap.theory,forged_swap));

    lp::Policy policy;
    policy.allowed_axioms.insert("premise");
    Workspace axiomatic{Session(lp::Logic::ClassicalHOL,policy)};
    axiomatic.load(R"(
theory AxiomaticSpecialization : HOL {
    axiom premise : forall x:Bool, x;
    theorem quantified : (forall x:Bool, x) proof { axiom premise; }
    theorem concrete : false proof { exact quantified with (false); }
    theorem dependent_cases : (true || false) -> false
        proof { intro h; cases h as ht, hf; exact quantified with (false); exact hf; }
}
)");
    const auto& dependent=axiomatic.session().proofs().at("concrete");
    CHECK(dependent.theorem.status()==lp::Status::AxiomDependent);
    CHECK(dependent.theorem.dependencies()==policy.allowed_axioms);
    CHECK(lp::Kernel().check(axiomatic.session().theory(),dependent.certificate,policy));
    CHECK(!lp::Kernel().check(axiomatic.session().theory(),dependent.certificate));
    const auto& dependent_cases=axiomatic.session().proofs().at("dependent_cases");
    CHECK(dependent_cases.theorem.status()==lp::Status::AxiomDependent);
    CHECK(dependent_cases.theorem.dependencies()==policy.allowed_axioms);
    CHECK(!lp::Kernel().check(dependent_cases.theory,dependent_cases.certificate));

    auto language=LanguageParser(R"(
language E {
    root exp;
    sort exp:Int;
    constructor L(x:Int):exp=x;
    law refl : forall x:Int, x=x proof { intro x; reflexivity; }
    law instance : eval_L(2)=eval_L(2) proof { exact refl with (eval_L(2)); }
}
)").parse();
    CHECK(language.laws.size()==3);
    CHECK(lp::Kernel().check(language.language.theory(),language.laws.back().proof));

    std::cout<<"frontend: checked declarations, scripts, rollback, diagnostics and foundations passed\n";
}
