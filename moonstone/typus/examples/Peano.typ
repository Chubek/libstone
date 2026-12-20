module Peano
inductive Nat : Type {
  Zero : Nat
  Succ : Nat -> Nat
}
compute Add : Nat -> Nat -> Nat {
  Add(Zero,m) => m
  Add(Succ(n),m) => Succ(Add(n,m))
}
compute Multiply : Nat -> Nat -> Nat {
  Multiply(Zero,m) => Zero
  Multiply(Succ(n),m) => Add(m,Multiply(n,m))
}
inductive Vec(A : Type) : Nat -> Type {
  Nil : Vec(A,Zero)
  Cons : forall n : Nat. A -> Vec(A,n) -> Vec(A,Succ(n))
}
def sample : Vec(Int,Succ(Zero)) = Cons(Int,Zero,42,Nil(Int))
record Sized(A : Type) {
  length : Nat
  data : Vec(A,length)
}
def packed : Sized(Int) = MkSized(Int,Succ(Zero),sample)
alias Dynamic(A : Type) = sigma (n : Nat). Vec(A,n)
def dynamic : Dynamic(Int) = pair(Succ(Zero),sample)
inductive Equal(A : Type, x : A) : A -> Prop {
  Refl : Equal(A,x,x)
}
theorem reflexivity : forall x : Nat. Equal(Nat,x,x) =
  lambda x : Nat => Refl(Nat,x)
theorem leftZero(n : Nat) : Equal(Nat,Add(Zero,n),n) = Refl(Nat,n)
theorem Identity(P : Prop) : P -> P = lambda x : P => x
theorem Transitivity(P Q R : Prop) : (P -> Q) -> (Q -> R) -> P -> R =
  lambda f : P -> Q => lambda g : Q -> R => lambda x : P => g(f(x))
