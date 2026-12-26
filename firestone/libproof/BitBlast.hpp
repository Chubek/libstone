#pragma once
#include "Resolution.hpp"

namespace Firestone::proof {
// A deterministic bit-blasting encoder. Vectors are little endian, gates
// carry definitional Tseitin clauses and fresh inputs are keyed by term syntax.
// Every bitblast certificate is bound to the exact original HOL judgment.
struct BitBlastEncoding { CNF clauses;std::size_t variables; };
class BitBlaster {
    using Word=std::vector<Literal>;
    Budget& b_;
    CNF cnf_;
    std::size_t vars_=0;
    Literal one_=0;
    std::map<Term,Word> cache_;
    std::map<std::vector<Literal>,Literal> gates_;
    Literal next(){
        b_.tick();bounded(vars_<b_.limits().nodes&&vars_<static_cast<std::size_t>(std::numeric_limits<Literal>::max()),"bitblast variable limit");
        return static_cast<Literal>(++vars_);
    }
    void clause(Clause row){
        b_.tick(row.size()+1);bounded(cnf_.size()<b_.limits().nodes,"bitblast clause limit");cnf_.push_back(std::move(row));
    }
    Literal land(Literal x,Literal y){
        if(x==one_)return y;
        if(y==one_)return x;
        if(x==-one_||y==-one_||x==-y)return -one_;
        if(x==y)return x;
        if(x>y)std::swap(x,y);
        std::vector<Literal> key{0,x,y};auto i=gates_.find(key);if(i!=gates_.end())return i->second;
        auto v=next();gates_.emplace(std::move(key),v);clause({-v,x});clause({-v,y});clause({v,-x,-y});return v;
    }
    Literal lor(Literal x,Literal y){return -land(-x,-y);}
    Literal lxor(Literal x,Literal y){
        if(x==y)return -one_;
        if(x==-y)return one_;
        if(x==one_)return -y;
        if(y==one_)return -x;
        if(x==-one_)return y;
        if(y==-one_)return x;
        // Canonicalize sign and operand order; XOR of two negatives is unchanged.
        bool invert=(x<0)!=(y<0);if(x<0)x=-x;if(y<0)y=-y;if(x>y)std::swap(x,y);
        std::vector<Literal> key{1,x,y};auto i=gates_.find(key);Literal v;
        if(i!=gates_.end())v=i->second;
        else{v=next();gates_.emplace(std::move(key),v);clause({-v,x,y});clause({-v,-x,-y});clause({v,-x,y});clause({v,x,-y});}
        return invert?-v:v;
    }
    Literal mux(Literal select,Literal yes,Literal no){
        if(yes==no)return yes;
        if(select==one_)return yes;
        if(select==-one_)return no;
        return lor(land(select,yes),land(-select,no));
    }
    Word add(const Word& a,const Word& b,Literal carry){
        require(a.size()==b.size(),"bitblast add width");Word out;
        for(std::size_t i=0;i<a.size();++i){
            b_.tick();auto parity=lxor(a[i],b[i]);out.push_back(lxor(parity,carry));
            carry=lor(land(a[i],b[i]),land(carry,parity));
        }
        return out;
    }
    Literal equal_words(const Word& a,const Word& b){
        require(a.size()==b.size(),"bitblast equality width");Literal v=one_;
        for(std::size_t i=0;i<a.size();++i){b_.tick();v=land(v,-lxor(a[i],b[i]));}return v;
    }
    Literal ult(const Word& a,const Word& b){
        require(a.size()==b.size(),"bitblast compare width");Literal less=-one_;
        for(std::size_t i=0;i<a.size();++i){b_.tick();less=lor(land(-a[i],b[i]),land(-lxor(a[i],b[i]),less));}
        return less;
    }
    Word opaque(std::size_t width){Word out;for(std::size_t i=0;i<width;++i)out.push_back(next());return out;}
    Word bits_of(const Term& t){
        b_.tick();auto known=cache_.find(t);if(known!=cache_.end())return known->second;
        auto kind=t.type().kind();require(kind==Sort::Bool||kind==Sort::BitVector,"bitblast requires Boolean or bitvector sort");
        auto width=kind==Sort::Bool?std::size_t(1):t.type().width();
        bounded(width<=b_.limits().bits,"bitblast width limit");
        Word out;
        const auto& a=t.args();
        if(t.op()==Op::True||t.op()==Op::False)out={t.op()==Op::True?one_:-one_};
        else if(t.op()==Op::Number){Integer n(t.symbol());for(std::size_t i=0;i<width;++i){b_.tick();out.push_back(n.test_bit(i)?one_:-one_);}}
        else if(t.op()==Op::Imp||t.op()==Op::And||t.op()==Op::Or||t.op()==Op::Not){
            auto x=bits_of(a[0])[0];
            if(t.op()==Op::Not)out={-x};
            else{auto y=bits_of(a[1])[0];out={t.op()==Op::Imp?lor(-x,y):t.op()==Op::And?land(x,y):lor(x,y)};}
        }else if(t.op()==Op::Equal&&(a[0].type().kind()==Sort::Bool||a[0].type().kind()==Sort::BitVector)){
            auto x=bits_of(a[0]),y=bits_of(a[1]);out={equal_words(x,y)};
        }else if(t.op()==Op::BvUle||t.op()==Op::BvUlt){
            auto x=bits_of(a[0]),y=bits_of(a[1]);out={t.op()==Op::BvUlt?ult(x,y):-ult(y,x)};
        }else if(kind==Sort::BitVector&&(t.op()==Op::Add||t.op()==Op::Sub||t.op()==Op::Neg||t.op()==Op::Mul||
                   t.op()==Op::BvAnd||t.op()==Op::BvOr||t.op()==Op::BvXor||t.op()==Op::BvNot||t.op()==Op::BvShl||t.op()==Op::BvLShr)){
            auto x=bits_of(a[0]);
            if(t.op()==Op::BvNot){for(auto bit:x)out.push_back(-bit);}
            else if(t.op()==Op::Neg){for(auto& bit:x)bit=-bit;out=add(Word(width,-one_),x,one_);}
            else{
                auto y=bits_of(a[1]);
                if(t.op()==Op::Add)out=add(x,y,-one_);
                else if(t.op()==Op::Sub){for(auto& bit:y)bit=-bit;out=add(x,y,one_);}
                else if(t.op()==Op::Mul){
                    out.assign(width,-one_);
                    for(std::size_t i=0;i<width;++i){
                        Word partial(width,-one_);
                        for(std::size_t j=i;j<width;++j){b_.tick();partial[j]=land(x[j-i],y[i]);}
                        out=add(out,partial,-one_);
                    }
                }else if(t.op()==Op::BvShl||t.op()==Op::BvLShr){
                    out=x;std::size_t distance=1;
                    for(std::size_t i=0;i<width;++i){
                        Word shifted(width,-one_);
                        if(distance<width){
                            for(std::size_t j=0;j<width;++j){
                                b_.tick();
                                if(t.op()==Op::BvShl){if(j>=distance)shifted[j]=out[j-distance];}
                                else if(j<width-distance)shifted[j]=out[j+distance];
                            }
                        }
                        for(std::size_t j=0;j<width;++j){b_.tick();shifted[j]=mux(y[i],shifted[j],out[j]);}
                        out=std::move(shifted);distance=distance>=width||distance>width/2?width:distance*2;
                    }
                }else for(std::size_t i=0;i<width;++i){
                    b_.tick();out.push_back(t.op()==Op::BvAnd?land(x[i],y[i]):t.op()==Op::BvOr?lor(x[i],y[i]):lxor(x[i],y[i]));
                }
            }
        }else out=opaque(width); // Relax uninterpreted Bool/BV terms consistently.
        require(out.size()==width,"bitblast width mismatch");cache_.emplace(t,out);return out;
    }
public:
    explicit BitBlaster(Budget& budget):b_(budget){one_=next();clause({one_});}
    BitBlastEncoding encode(const Judgment& j){
        for(const auto& a:j.assumptions){require(a.type()==Type::boolean(),"bitblast assumption type");clause({bits_of(a)[0]});}
        require(j.conclusion.type()==Type::boolean(),"bitblast claim type");clause({-bits_of(j.conclusion)[0]});return {std::move(cnf_),vars_};
    }
};
inline bool verify_bitblast(const Judgment& j,const CNF& proof,Budget& b){
    auto e=BitBlaster(b).encode(j);return verify_rup_encoding(std::move(e.clauses),e.variables,proof,b);
}
inline std::optional<CNF> generate_bitblast(const Judgment& j,Budget& b){
    auto e=BitBlaster(b).encode(j);return generate_rup_encoding(std::move(e.clauses),e.variables,b);
}
}
