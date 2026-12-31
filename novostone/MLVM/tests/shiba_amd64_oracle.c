/* C caller and callee for a wrapper generated from checked Shiba30 facts. */
#include <stdio.h>
typedef struct { double fp; long n; } Mix;
extern Mix mlvm_bridge_wrapper(Mix,long,double);
Mix callee_bridge(Mix m,long n,double d) {return (Mix){m.fp+d,m.n+n};}
int main(void) {
    for(long i=-1024;i<1024;++i){
        Mix r=mlvm_bridge_wrapper((Mix){i+0.25,i},-i,0.5);
        if(r.fp!=i+0.75||r.n!=0)return 1;
    }
    puts("2,048 C ABI calls derived from Shiba30 checked signature passed");
    return 0;
}
