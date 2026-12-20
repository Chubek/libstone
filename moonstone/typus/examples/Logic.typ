module Logic
inductive And(P Q : Prop) : Prop { Both : P -> Q -> And(P,Q) }
inductive Or(P Q : Prop) : Prop { Left : P -> Or(P,Q) Right : Q -> Or(P,Q) }
inductive Bottom : Prop {}
alias Not(P : Prop) = P -> Bottom
theorem swap(P Q : Prop) : P -> Q -> And(Q,P) =
  lambda p : P => lambda q : Q => Both(Q,P,q,p)
context Semigroup {
    assume A : Type
    assume op : A -> A -> A
    assume P : Prop
    theorem twice : P -> And(P,P) = lambda x : P => Both(P,P,x,x)
}
context Monoid extends Semigroup {
    assume identity : A
    signature combine : A -> A
}
