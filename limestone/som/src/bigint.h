/* Private implementation, included by som.c after the arena helpers. */
#include <float.h>

/* Bound the temporary stack buffers as well as the arena-backed values. */
#define BIG_LIMBS 512
#define BIG_BITS (32 * BIG_LIMBS)
_Static_assert(DBL_MAX_EXP<=BIG_BITS,"Double exceeds the Integer scratch range");

struct BigInt {
    size_t size;
    int negative;
    uint32_t limb[];
};
typedef struct {
    const uint32_t *limb;
    size_t size;
    int negative;
} BigView;

static void big_charge(som_vm *v,size_t work) {
    if(work>v->fuel) stop(v,"instruction budget exhausted");
    v->fuel-=work;
}
static size_t big_trim(const uint32_t *limb,size_t size) {
    while(size&&!limb[size-1]) size--;
    return size;
}
static BigView big_view(Obj x,uint32_t small[2]) {
    if(x->wide_integer) {
        const BigInt *b=x->u.big;
        return (BigView){b->limb,b->size,b->negative};
    }
    int64_t i=x->u.i;
    uint64_t magnitude=i<0?0-(uint64_t)i:(uint64_t)i;
    small[0]=(uint32_t)magnitude;
    small[1]=(uint32_t)(magnitude>>32);
    return (BigView){small,small[1]?2:small[0]?1:0,i<0};
}
static Obj big_finish(som_vm *v,const uint32_t *limb,size_t size,int negative) {
    size=big_trim(limb,size);
    if(size>BIG_LIMBS) stop(v,"Integer precision limit exceeded");
    Obj x=make(v,SOM_INTEGER);
    if(size<=2) {
        uint64_t magnitude=size?limb[0]:0;
        if(size==2) magnitude|=(uint64_t)limb[1]<<32;
        if(magnitude<=(uint64_t)INT64_MAX+(unsigned)negative) {
            x->u.i=magnitude>(uint64_t)INT64_MAX?INT64_MIN:
                negative?-(int64_t)magnitude:(int64_t)magnitude;
            return x;
        }
    }
    BigInt *b=alloc_vm(v,sizeof *b+size*sizeof *limb);
    b->size=size;
    b->negative=negative;
    memcpy(b->limb,limb,size*sizeof *limb);
    x->u.big=b;
    x->wide_integer=1;
    return x;
}
static Obj big_parse(som_vm *v,const char *s,size_t length,int negative) {
    uint32_t limb[BIG_LIMBS];
    size_t size=0;
    for(size_t i=0;i<length;i++) {
        if(s[i]<'0'||s[i]>'9') stop(v,"invalid Integer string");
        big_charge(v,1+size);
        uint64_t carry=(unsigned)(s[i]-'0');
        for(size_t j=0;j<size;j++) {
            carry+=(uint64_t)limb[j]*10;
            limb[j]=(uint32_t)carry;
            carry>>=32;
        }
        if(carry) {
            if(size==BIG_LIMBS) stop(v,"Integer precision limit exceeded");
            limb[size++]=(uint32_t)carry;
        }
    }
    return big_finish(v,limb,size,negative);
}
static int big_compare_magnitude(BigView x,BigView y) {
    if(x.size!=y.size) return x.size<y.size?-1:1;
    for(size_t i=x.size;i;i--)
        if(x.limb[i-1]!=y.limb[i-1]) return x.limb[i-1]<y.limb[i-1]?-1:1;
    return 0;
}
static int big_compare(BigView x,BigView y) {
    if(x.negative!=y.negative) return x.negative?-1:1;
    int order=big_compare_magnitude(x,y);
    return x.negative?-order:order;
}
static Obj big_negated(som_vm *v,Obj x) {
    uint32_t small[2];
    BigView number=big_view(x,small);
    return big_finish(v,number.limb,number.size,!number.negative);
}
/* Subtract y from x given |x| >= |y|. The output may alias x. */
static void big_difference(uint32_t *out,BigView x,BigView y) {
    uint64_t borrow=0;
    for(size_t i=0;i<x.size;i++) {
        uint64_t digit=x.limb[i];
        uint64_t subtrahend=borrow+(i<y.size?y.limb[i]:0);
        out[i]=(uint32_t)(digit-subtrahend);
        borrow=digit<subtrahend;
    }
}
static Obj big_sum(som_vm *v,BigView x,BigView y) {
    uint32_t out[BIG_LIMBS+1];
    size_t size=x.size>y.size?x.size:y.size;
    big_charge(v,size);
    if(x.negative!=y.negative) {
        if(big_compare_magnitude(x,y)<0) {
            BigView saved=x; x=y; y=saved;
        }
        big_difference(out,x,y);
        return big_finish(v,out,x.size,x.negative);
    }
    uint64_t carry=0;
    for(size_t i=0;i<size;i++) {
        carry+=(i<x.size?x.limb[i]:0);
        carry+=(i<y.size?y.limb[i]:0);
        out[i]=(uint32_t)carry;
        carry>>=32;
    }
    out[size]=(uint32_t)carry;
    return big_finish(v,out,size+1,x.negative);
}
static Obj big_product(som_vm *v,BigView x,BigView y) {
    uint32_t out[BIG_LIMBS+1]={0};
    if(!x.size||!y.size) return big_finish(v,out,0,0);
    size_t size=x.size+y.size;
    if(size>BIG_LIMBS+1) stop(v,"Integer precision limit exceeded");
    big_charge(v,x.size*y.size);
    for(size_t i=0;i<x.size;i++) {
        uint64_t carry=0;
        for(size_t j=0;j<y.size;j++) {
            carry+=(uint64_t)x.limb[i]*y.limb[j]+out[i+j];
            out[i+j]=(uint32_t)carry;
            carry>>=32;
        }
        out[i+y.size]=(uint32_t)carry;
    }
    return big_finish(v,out,size,x.negative!=y.negative);
}
static uint32_t big_divide_word(uint32_t *out,const uint32_t *limb,size_t size,uint32_t divisor) {
    uint64_t rem=0;
    for(size_t i=size;i;i--) {
        rem=(rem<<32)|limb[i-1];
        out[i-1]=(uint32_t)(rem/divisor);
        rem%=divisor;
    }
    return (uint32_t)rem;
}
static size_t big_bit_size(BigView x) {
    if(!x.size) return 0;
    size_t bits=(x.size-1)*32;
    for(uint32_t high=x.limb[x.size-1];high;high>>=1) bits++;
    return bits;
}
static Obj big_division(som_vm *v,BigView x,BigView y,const char *selector) {
    if(!y.size) stop(v,"division by zero");
    uint32_t quotient[BIG_LIMBS]={0}, remainder[BIG_LIMBS+1];
    BigView rem={remainder,0,0};
    if(y.size==1) {
        big_charge(v,x.size);
        remainder[0]=big_divide_word(quotient,x.limb,x.size,y.limb[0]);
        rem.size=remainder[0]!=0;
    } else {
        for(size_t bit=big_bit_size(x);bit;bit--) {
            size_t k=bit-1;
            uint32_t carry=(x.limb[k/32]>>(k%32))&1u;
            big_charge(v,1+rem.size);
            for(size_t j=0;j<rem.size;j++) {
                uint32_t next=remainder[j]>>31;
                remainder[j]=(remainder[j]<<1)|carry;
                carry=next;
            }
            if(carry) remainder[rem.size++]=carry;
            if(big_compare_magnitude(rem,y)>=0) {
                big_difference(remainder,rem,y);
                rem.size=big_trim(remainder,rem.size);
                quotient[k/32]|=UINT32_C(1)<<(k%32);
            }
        }
    }
    if(SAME(selector,"/")) return big_finish(v,quotient,x.size,x.negative!=y.negative);
    if(SAME(selector,"%")&&rem.size&&x.negative!=y.negative) {
        big_difference(quotient,y,rem);
        return big_finish(v,quotient,y.size,y.negative);
    }
    return big_finish(v,remainder,rem.size,x.negative);
}
static char *big_decimal(som_vm *v,const BigInt *x) {
    uint32_t limb[BIG_LIMBS];
    char buffer[BIG_BITS/3+3];
    memcpy(limb,x->limb,x->size*sizeof *limb);
    size_t size=x->size,pos=sizeof buffer;
    while(size) {
        big_charge(v,size);
        uint32_t digit=big_divide_word(limb,limb,size,10);
        buffer[--pos]=(char)('0'+digit);
        size=big_trim(limb,size);
    }
    if(x->negative) buffer[--pos]='-';
    return copy(v,buffer+pos,sizeof buffer-pos);
}

/* Convert finite Double magnitudes to truncated integer limbs for exact comparisons. */
static BigView big_double_parts(double d,uint32_t limb[BIG_LIMBS]) {
    double magnitude=fabs(trunc(d));
    int exponent;
    frexp(magnitude,&exponent);
    size_t size=exponent>0?((size_t)exponent+31)/32:0;
    for(size_t i=size;i;i--) {
        int shift=(int)((i-1)*32);
        double high=trunc(ldexp(magnitude,-shift));
        limb[i-1]=(uint32_t)high;
        magnitude-=ldexp(high,shift);
    }
    return (BigView){limb,size,d<0&&size!=0};
}
static double big_scaled(BigView x,int *exponent) {
    size_t bits=big_bit_size(x);
    size_t bottom=bits>DBL_MANT_DIG?bits-DBL_MANT_DIG:0;
    double value=0;
    for(size_t i=bits;i>bottom;i--) {
        size_t bit=i-1;
        value=value*2+((x.limb[bit/32]>>(bit%32))&1u);
    }
    if(bottom) {
        size_t guard=bottom-1;
        uint32_t word=x.limb[guard/32];
        uint32_t mask=UINT32_C(1)<<(guard%32);
        if(word&mask) {
            int sticky=(word&(mask-1))!=0;
            for(size_t i=0;i<guard/32&&!sticky;i++) sticky=x.limb[i]!=0;
            if(sticky||((x.limb[bottom/32]>>(bottom%32))&1u)) value+=1;
        }
    }
    *exponent=(int)bottom;
    return x.negative?-value:value;
}
static double big_as_double(Obj x) {
    uint32_t small[2];
    int exponent;
    double scaled=big_scaled(big_view(x,small),&exponent);
    return ldexp(scaled,exponent);
}
static double big_floating_division(BigView x,BigView y) {
    int left_exponent,right_exponent;
    double left=big_scaled(x,&left_exponent),right=big_scaled(y,&right_exponent);
    return ldexp(left/right,left_exponent-right_exponent);
}
static Obj big_shift(som_vm *v,BigView x,size_t shift,int right) {
    uint32_t out[BIG_LIMBS+1]={0};
    if(!x.size) return big_finish(v,out,0,0);
    size_t whole=shift/32,parts=shift%32;
    big_charge(v,x.size);
    if(!right) {
        if(shift>BIG_BITS-big_bit_size(x)) stop(v,"Integer precision limit exceeded");
        uint64_t carry=0;
        for(size_t i=0;i<x.size;i++) {
            carry|=(uint64_t)x.limb[i]<<parts;
            out[i+whole]=(uint32_t)carry;
            carry>>=32;
        }
        out[x.size+whole]=(uint32_t)carry;
        return big_finish(v,out,x.size+whole+1,x.negative);
    }
    if(whole>=x.size) {
        out[0]=(unsigned)x.negative;
        return big_finish(v,out,1,x.negative);
    }
    size_t size=x.size-whole;
    for(size_t i=0;i<size;i++) {
        uint64_t digits=x.limb[i+whole];
        if(i+1<size) digits|=(uint64_t)x.limb[i+whole+1]<<32;
        out[i]=(uint32_t)(digits>>parts);
    }
    if(x.negative) {
        int lost=(x.limb[whole]&((UINT32_C(1)<<parts)-1))!=0;
        for(size_t i=0;i<whole;i++) lost|=x.limb[i]!=0;
        if(lost) {
            size_t i=0;
            while(i<size&&++out[i]==0) i++;
            if(i==size) out[size++]=1;
        }
    }
    return big_finish(v,out,size,x.negative);
}
static uint32_t big_twos_digit(BigView x,size_t i,uint32_t *carry) {
    uint32_t digit=i<x.size?x.limb[i]:0;
    if(!x.negative) return digit;
    uint32_t result=~digit+*carry;
    *carry=*carry&&result==0;
    return result;
}
static Obj big_bitwise(som_vm *v,BigView x,BigView y,int xor) {
    uint32_t out[BIG_LIMBS+1];
    size_t size=(x.size>y.size?x.size:y.size)+1;
    uint32_t left_carry=1,right_carry=1;
    big_charge(v,size);
    for(size_t i=0;i<size;i++) {
        uint32_t left=big_twos_digit(x,i,&left_carry);
        uint32_t right=big_twos_digit(y,i,&right_carry);
        out[i]=xor?left^right:left&right;
    }
    int negative=out[size-1]!=0;
    if(negative) {
        uint32_t carry=1;
        for(size_t i=0;i<size;i++) {
            out[i]=~out[i]+carry;
            carry=carry&&out[i]==0;
        }
    }
    return big_finish(v,out,size,negative);
}
