#include <Weighstone/CCINT.hpp>
#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
using namespace weighstone::ccint;
#define CHECK(...) do{if(!(__VA_ARGS__))throw std::runtime_error(std::string("extended arithmetic:")+std::to_string(__LINE__)+": " #__VA_ARGS__);}while(false)

static void integer_semantics(){
    for(unsigned w=1;w<=4;++w)for(auto sign:{Signedness::unsigned_integer,Signedness::signed_integer})
    for(auto mode:{OverflowMode::wrapping,OverflowMode::saturating,OverflowMode::undefined,OverflowMode::trapping,OverflowMode::poison}){
        IntegerSemantics s{w,sign,mode};const int mod=1<<w,lo=sign==Signedness::signed_integer?-mod/2:0,hi=sign==Signedness::signed_integer?mod/2-1:mod-1;
        for(int i=0;i<mod;++i)for(int j=0;j<mod;++j){
            BitVector a(w,i),b(w,j);const int x=sign==Signedness::signed_integer&&i>=mod/2?i-mod:i,y=sign==Signedness::signed_integer&&j>=mod/2?j-mod:j;
            for(auto op:{IntOp::add,IntOp::sub,IntOp::mul,IntOp::div,IntOp::rem}){
                const auto actual=evaluate_integer(s,op,a,b);
                if((op==IntOp::div||op==IntOp::rem)&&y==0){CHECK(actual.status==IntStatus::trap&&actual.division_by_zero&&!actual.value);continue;}
                const int raw=op==IntOp::add?x+y:op==IntOp::sub?x-y:op==IntOp::mul?x*y:op==IntOp::div?x/y:x%y;
                bool overflow=raw<lo||raw>hi;
                if(op==IntOp::rem)overflow=x/y<lo||x/y>hi;
                CHECK(actual.overflow==overflow);
                if(!overflow||mode==OverflowMode::wrapping||mode==OverflowMode::saturating){
                    CHECK(actual.defined());
                    int expected=raw;
                    if(mode==OverflowMode::saturating)expected=std::clamp(raw,lo,hi);
                    CHECK(*actual.value==BitVector(w,expected));
                }else{
                    auto expected=mode==OverflowMode::poison?IntStatus::poison:mode==OverflowMode::undefined?IntStatus::undefined:IntStatus::trap;
                    CHECK(actual.status==expected&&!actual.value);
                }
            }
        }
    }
    IntegerSemantics s{8,Signedness::signed_integer,OverflowMode::poison,ExceptionalMode::undefined};
    CHECK(integer_shift(s,IntOp::shl,BitVector(8,1),8).status==IntStatus::undefined);
    CHECK(integer_shift(s,IntOp::shl,BitVector(8,127),1).status==IntStatus::poison);
    s.shifts=ShiftMode::totalizing;CHECK(integer_shift(s,IntOp::ashr,BitVector(8,255),50).value==BitVector(8,255));
    s.shifts=ShiftMode::modulo_width;CHECK(integer_shift(s,IntOp::shl,BitVector(8,1),9).value==BitVector(8,2));
    s.reject_negative_left_shift=true;CHECK(integer_shift(s,IntOp::shl,BitVector(8,255),0).invalid_shift);
    auto poison=encode_integer(s,128);
    CHECK(fold_integer(s,IntOp::add,poison,constant_value(BitVector(8,1))).status==IntStatus::poison);
    CHECK(fold_select(constant_value(BitVector(1,0)),poison,constant_value(BitVector(8,2))).value==BitVector(8,2));
    CHECK(fold_compare(s,IntComparison::less,constant_value(BitVector(8,255)),constant_value(BitVector(8,0))).value==BitVector(1,1));
    CHECK(fold_convert(s,IntegerSemantics{16},constant_value(BitVector(8,255))).value==BitVector(16,65535));
}
static void domains(){
    for(int lo=-9;lo<=9;++lo)for(int hi=lo;hi<=9;++hi){
        auto r=WrappedInterval::from_math(3,Interval(lo,hi));
        for(int x=0;x<8;++x){bool present=false;for(int y=lo;y<=hi;++y)present|=((y%8+8)%8)==x;CHECK(r.contains(BitVector(3,x))==present);}
    }
    for(int lo=0;lo<=7;++lo)for(int hi=lo;hi<=7;++hi)
    for(int q=0;q<=7;++q)for(int r=q;r<=7;++r){
        auto a=AbstractBitVector(WrappedInterval(3,{Interval(lo,hi)}),KnownBits(3));
        auto b=AbstractBitVector(WrappedInterval(3,{Interval(q,r)}),KnownBits(3));
        auto sum=a.add(b),sub=a.sub(b),mul=a.mul(b),and_=a.bit_and(b),or_=a.bit_or(b),xor_=a.bit_xor(b),joined=a.join(b),met=a.meet(b);
        for(int x=0;x<8;++x){
            BitVector vx(3,x);
            CHECK(joined.contains(vx)||(!a.contains(vx)&&!b.contains(vx)));
            CHECK(!met.contains(vx)||(a.contains(vx)&&b.contains(vx)));
            if(a.contains(vx)){CHECK(a.trunc(2).contains(vx.trunc(2)));CHECK(a.zext(5).contains(vx.zext(5)));CHECK(a.sext(5).contains(vx.sext(5)));}
            if(a.contains(vx))for(int y=0;y<8;++y)if(b.contains(BitVector(3,y))){
                BitVector vy(3,y);
                CHECK(sum.contains(vx+vy)&&sub.contains(vx-vy)&&mul.contains(vx*vy));
                CHECK(and_.contains(vx&vy)&&or_.contains(vx|vy)&&xor_.contains(vx^vy));
            }
        }
    }
    for(int m=0;m<=4;++m)for(int n=0;n<=4;++n)for(int r=0;r<=7;++r){
        ReducedProduct a(AbstractBitVector::top(3),Congruence(r,m));
        ReducedProduct b(AbstractBitVector::top(3),Congruence(3,n));
        auto sum=a.add(b),sub=a.sub(b),mul=a.mul(b);
        for(int x=0;x<8;++x)if(a.contains(BitVector(3,x)))for(int y=0;y<8;++y)if(b.contains(BitVector(3,y))){
            CHECK(sum.contains(BitVector(3,x+y)));CHECK(sub.contains(BitVector(3,x-y)));CHECK(mul.contains(BitVector(3,x*y)));
        }
    }
    auto contradiction=ReducedProduct(AbstractBitVector(WrappedInterval::top(3),KnownBits(3,1,0)),Congruence(1,2));
    CHECK(contradiction.empty());
    CHECK(required_bits(Interval(-8,7),Signedness::signed_integer)==4);
    CHECK(required_bits(Interval(0,255),Signedness::unsigned_integer)==8);
    CHECK(signed_bits(-1)==1&&signed_bits(1)==2);
    auto x=AbstractBitVector(WrappedInterval(8,{Interval(0,31)}),KnownBits(8));
    CHECK(can_narrow(x,5,Signedness::unsigned_integer)&&!can_narrow(x,5,Signedness::signed_integer));
    IntegerSemantics signed_trap{8,Signedness::signed_integer,OverflowMode::trapping};
    CHECK(multiply_by_power_of_two(signed_trap,x,4).status==ProofStatus::Proven);
    CHECK(multiply_by_power_of_two(signed_trap,x,8).status==ProofStatus::Unknown);
    CHECK(divide_by_power_of_two(signed_trap,x,4).replacement==IntOp::ashr);
    CHECK(divide_by_power_of_two(signed_trap,AbstractBitVector::top(8),4).status==ProofStatus::Unknown);
    auto near_max=AbstractBitVector(WrappedInterval::from_math(8,Interval(120,127)),KnownBits(8));
    auto ten=AbstractBitVector::point(BitVector(8,10));
    auto trapped=abstract_evaluate(signed_trap,IntOp::add,near_max,ten,0);
    CHECK(trapped.must_overflow&&trapped.may_overflow&&trapped.values.empty()&&trapped.exceptional.contains(IntStatus::trap));
    signed_trap.overflow=OverflowMode::saturating;
    auto saturated=abstract_evaluate(signed_trap,IntOp::add,near_max,ten,0);
    CHECK(saturated.values.contains(BitVector(8,127))&&saturated.exceptional.empty());
    signed_trap.overflow=OverflowMode::poison;
    auto small=abstract_evaluate(signed_trap,IntOp::add,near_max,ten);
    CHECK(small.complete&&small.must_overflow&&small.exceptional.contains(IntStatus::poison));

}
static void induction(){
    ScalarEvolution evolution{LinearExpr::variable("start"),3};
    CHECK(evolution.at({{"start",2}},4)==14);
    CHECK(evolution.range({{"start",Interval(2,4)}},Interval(0,2))==Interval(2,10));
    CHECK(exact_trip_count(2,3,14,LoopComparison::less).iterations==4);
    CHECK(exact_trip_count(2,3,14,LoopComparison::less_equal).iterations==5);
    CHECK(exact_trip_count(5,-2,-2,LoopComparison::greater).iterations==4);
    CHECK(exact_trip_count(1,2,6,LoopComparison::not_equal).status==TripStatus::nonterminating);
    CHECK(exact_trip_count(1,2,7,LoopComparison::not_equal).iterations==3);
    CHECK(exact_trip_count(2,0,2,LoopComparison::equal).status==TripStatus::nonterminating);
    CHECK(exact_trip_count(2,1,2,LoopComparison::equal).iterations==1);
    TripCountFormula formula{evolution,LinearExpr::variable("n"),LoopComparison::less};
    CHECK(formula.evaluate({{"start",2},{"n",14}}).iterations==4);
    CHECK(formula.range({{"start",Interval(0,2)},{"n",Interval(8,10)}})==Interval(2,4));
    IntegerSemantics sem{8,Signedness::signed_integer,OverflowMode::trapping};
    SSAArithmeticMap nodes{
        {"p",{SSAArithmetic::phi,{"init","next"},{},false,sem}},
        {"init",{SSAArithmetic::constant,{},126,true,sem}},
        {"next",{SSAArithmetic::add,{"p","one"},{},false,sem}},
        {"one",{SSAArithmetic::constant,{},1,true,sem}}
    };
    auto iv=recognize_induction(nodes,"p");CHECK(iv&&iv->evolution.step==1&&iv->needs_range_proof());
    CHECK(machine_trip_count(*iv,127,LoopComparison::less,{}).iterations==1);
    CHECK(machine_trip_count(*iv,127,LoopComparison::less_equal,{}).status==TripStatus::unknown);
    CHECK(prove_induction_valid(*iv,{},1)&&!prove_induction_valid(*iv,{},2));
    nodes["next"].operands={"one","p"};CHECK(recognize_induction(nodes,"p").has_value());
    nodes["next"].opcode=SSAArithmetic::sub;CHECK(!recognize_induction(nodes,"p"));
}
static void floats(){
    auto half=FPFormat::binary16(),single=FPFormat::binary32();
    // Exhaustively round-trip all finite 16-bit encodings, including subnormals
    // and both signs of zero, under exact rational decode and encoding.
    for(unsigned bits=0;bits<65536;++bits){
        FloatValue value(half,bits);auto exact=value.exact();
        if(exact){auto encoded=round_float(half,*exact,FPRounding::nearest_even,value.negative());CHECK(encoded.value.bits()==value.bits()&&!encoded.flags.inexact);}
    }
    auto one=round_float(single,Rational(BigInt(1))).value;
    CHECK(one.bits().unsigned_value()==0x3f800000);
    Rational halfway(BigInt(1),power_of_two(24));
    CHECK(round_float(single,Rational(BigInt(1))+halfway).value.bits()==one.bits());
    CHECK(round_float(single,Rational(BigInt(1))+halfway,FPRounding::toward_positive).value.bits().unsigned_value()==0x3f800001);
    auto tiny=round_float(single,Rational(1,power_of_two(150)));
    CHECK(tiny.value.classify()==FPClass::zero&&tiny.flags.underflow&&tiny.flags.inexact);
    auto upwards=round_float(single,Rational(1,power_of_two(150)),FPRounding::toward_positive);
    CHECK(upwards.value.bits().unsigned_value()==1&&upwards.flags.underflow);
    auto max=FloatValue::max_finite(single);
    auto overflow=evaluate_float(FPOp::mul,max,round_float(single,Rational(BigInt(2))).value);
    CHECK(overflow.value.classify()==FPClass::infinity&&overflow.flags.overflow&&overflow.flags.inexact);
    CHECK(evaluate_float(FPOp::mul,max,round_float(single,Rational(BigInt(2))).value,FPRounding::toward_zero).value.bits()==max.bits());
    auto zero=FloatValue::zero(single),negative_zero=FloatValue::zero(single,true),inf=FloatValue::infinity(single);
    CHECK(evaluate_float(FPOp::div,one,negative_zero).flags.divide_by_zero&&evaluate_float(FPOp::div,one,negative_zero).value.negative());
    CHECK(evaluate_float(FPOp::mul,inf,zero).flags.invalid);
    CHECK(evaluate_float(FPOp::sub,inf,inf).value.classify()==FPClass::nan);
    CHECK(evaluate_float(FPOp::add,negative_zero,negative_zero).value.negative());
    CHECK(evaluate_float(FPOp::sub,one,one,FPRounding::toward_negative).value.negative());
    CHECK(compare_float(zero,negative_zero)==std::strong_ordering::equal);
    CHECK(!compare_float(one,FloatValue::nan(single)));
    CHECK(evaluate_float(FPOp::add,FloatValue(single,0x7f800001),one).flags.invalid);
    CHECK(convert_float(half,one).value.bits().unsigned_value()==0x3c00);
    CHECK(convert_float(half,negative_zero).value.negative());
    auto fma=fused_multiply_add(one,one,one);
    CHECK(fma.value.bits().unsigned_value()==0x40000000&&!fma.flags.inexact);
    CHECK(fused_multiply_add(inf,zero,one).flags.invalid);

    // Compare finite and non-NaN native IEEE binary32 arithmetic to exact
    // rational software outcomes. NaN payload conventions deliberately differ.
    if constexpr(std::numeric_limits<float>::is_iec559&&sizeof(float)==sizeof(std::uint32_t)){
        std::mt19937 rng(12345);
        for(int i=0;i<1200;++i){
            auto a=static_cast<std::uint32_t>(rng()),b=static_cast<std::uint32_t>(rng());
            FloatValue x(single,a),y(single,b);
            if(x.classify()==FPClass::nan||y.classify()==FPClass::nan)continue;
            volatile float xf=std::bit_cast<float>(a),yf=std::bit_cast<float>(b);
            for(auto op:{FPOp::add,FPOp::sub,FPOp::mul,FPOp::div}){
                float host=op==FPOp::add?xf+yf:op==FPOp::sub?xf-yf:op==FPOp::mul?xf*yf:xf/yf;
                FloatValue hostval(single,std::bit_cast<std::uint32_t>(host));
                auto evaluated=evaluate_float(op,x,y).value;
                if(hostval.classify()==FPClass::nan)CHECK(evaluated.classify()==FPClass::nan);
                else CHECK(evaluated.bits()==hostval.bits());
            }
        }
    }
}
static void equivalence_cache(){
    auto x=MachineExpr::input("x"),two=MachineExpr::constant(BitVector(4,2)),one=MachineExpr::constant(BitVector(4,1));
    auto mul=MachineExpr::apply(IntOp::mul,{x,two}),shift=MachineExpr::apply(IntOp::shl,{x,one});
    IntegerSemantics modular{4,Signedness::signed_integer,OverflowMode::wrapping};
    std::map<std::string,WrappedInterval> domain{{"x",WrappedInterval::top(4)}};
    CHECK(prove_machine_equivalence(modular,mul,shift,domain).status==ProofStatus::Proven);
    modular.reject_negative_left_shift=true;
    auto bad=prove_machine_equivalence(modular,mul,shift,domain);
    CHECK(bad.status==ProofStatus::Refuted&&bad.witness&&bad.witness->at("x").sign_bit());
    CHECK(prove_machine_equivalence(modular,mul,shift,domain,{1,100,10}).status==ProofStatus::Unknown);
    CHECK(prove_machine_equivalence(modular,mul,shift,domain,{100,0,10}).status==ProofStatus::Unknown);
    QueryCache<int> cache(2);QueryKey a{"rev1","x","wrap","A","100"},b{"rev1","y","wrap","A","100"},c{"rev1","x","wrap","A","200"};
    CHECK(cache.get_or_compute(a,[]{return 1;})==1);
    CHECK(cache.get_or_compute(a,[]{return 2;})==1&&cache.hits()==1);
    cache.insert(b,2);CHECK(cache.find(a)==1);cache.insert(c,3);
    CHECK(!cache.find(b)&&cache.find(c)==3);
    cache.invalidate_revision("rev1");CHECK(cache.size()==0);
}
int main(){try{integer_semantics();domains();induction();floats();equivalence_cache();std::cout<<"Extended arithmetic checks passed\n";}
catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
