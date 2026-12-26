#pragma once
#include "DTT.hpp"
namespace Firestone::proof::dtt {
// Nat is the only recursive inductive family admitted in foundation v1.
// Sigma and Id have their own formation/introduction/elimination rules.
inline Expr nat_rec(Expr motive,Expr base,Expr step,Expr value){
    return Expr::make(Kind::NatRec,{motive,base,step,value});
}
inline Expr identity_elim(Expr type,Expr point,Expr motive,Expr base,Expr endpoint,Expr proof){
    return Expr::make(Kind::J,{type,point,motive,base,endpoint,proof});
}
}
