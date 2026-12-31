/* Independently compiled C callers and callees for generated ABI marshalling. */
#include <stdint.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
typedef struct { double fp; int64_t n; } Mix;
typedef struct { uint64_t x,y,z; } Wide;
typedef struct { unsigned char a,b,c; } Odd;
extern Mix mlvm_wrap_mix(void);
extern Wide mlvm_wrap_wide(void);
extern int64_t mlvm_wrap_var(void);
extern Odd mlvm_wrap_odd(void);
extern Mix mlvm_wrap_entry(Mix,int64_t,double);
extern Wide mlvm_wrap_entry_wide(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,
                                 Mix,double,uint64_t,__int128);

Mix callee_mix(Mix m,int64_t n,double d) { return (Mix){m.fp+d,m.n+n}; }
Wide callee_wide(uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e,uint64_t f,
                 Mix m,double x,uint64_t tail,__int128 big) {
    if(m.fp!=1.25||m.n!=99||x!=2.75||tail!=88)abort();
    if((uint64_t)big!=UINT64_C(0x8765432190abcdef)||
       (uint64_t)(big>>64)!=UINT64_C(0x1234567890abcdef))abort();
    return (Wide){a+b+c+d+e+f,(uint64_t)m.n,tail};
}
int64_t callee_var(int fixed,...) {
    va_list ap;va_start(ap,fixed);
    const double a=va_arg(ap,double),b=va_arg(ap,double);
    const int64_t n=va_arg(ap,int64_t);va_end(ap);
    return fixed+(int64_t)(a+b)+n;
}
Odd callee_odd(Odd o) {return (Odd){o.c,(unsigned char)(o.a+1),(unsigned char)(o.b+2)};}

int main(void) {
    /* Use runtime execution rather than comparing assembly strings. */
    for(unsigned i=0;i<1000;++i) {
        const Mix m=mlvm_wrap_mix();
        if(m.fp!=4.75||m.n!=42) return 1;
        const Wide w=mlvm_wrap_wide();
        if(w.x!=21||w.y!=99||w.z!=88) return 2;
        if(mlvm_wrap_var()!=110) return 3;
        const Odd o=mlvm_wrap_odd();
        if(o.a!=30||o.b!=11||o.c!=22) return 4;
        const Mix e=mlvm_wrap_entry((Mix){i+0.25,(int64_t)i},2,0.5);
        if(e.fp!=i+0.75||e.n!=(int64_t)i+2) return 5;
        const __int128 big=((__int128)UINT64_C(0x1234567890abcdef)<<64)|UINT64_C(0x8765432190abcdef);
        const Wide ew=mlvm_wrap_entry_wide(i,2,3,4,5,6,(Mix){1.25,99},2.75,88,big);
        if(ew.x!=i+20||ew.y!=99||ew.z!=88) return 6;
    }
    puts("6,000 independently linked C ABI calls passed");
    return 0;
}
