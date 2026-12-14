#!/bin/sh
# Reproducible differential test of the standalone VM and emitted C11 backend.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
lib=$root/library/yantlr
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cc=${CC:-cc}
"$cc" -std=c11 -Wall -Wextra -Wpedantic -Werror "$root/tests/test_yantlr_flow.c" -o "$work/test"
"$work/test" "$work/factorial.c"
cat > "$work/harness.c" <<'C'
#include "y1-flow.h"
#include <assert.h>
y1f_result y1_factorial_flow(const uint32_t *,size_t,size_t);
int main(void){
 const y1f_ins code[]={
 {Y1F_ARG,0,0,0},{Y1F_CONST,1,1,0},{Y1F_CONST,2,1,0},
 {Y1F_LT,3,2,0},{Y1F_BR,3,5,8},{Y1F_CALL,13,0,0},
 {Y1F_SUB,0,0,2},{Y1F_JMP,3,0,0},{Y1F_CONST,4,0,0},
 {Y1F_STORE,4,1,0},{Y1F_LOAD,5,4,0},{Y1F_RETURN,5,0,0},
 {Y1F_RETURN,0,0,0},{Y1F_MUL,1,1,0},{Y1F_RET,0,0,0}};
 const y1f_program p={code,15,6,1,1};
 for(uint32_t x=0;x<50;++x){
  for(size_t fuel=1;fuel<500;fuel+=7){
   y1f_result a=y1f_run(&p,&x,1,fuel),b=y1_factorial_flow(&x,1,fuel);
   assert(a.status==b.status&&a.value==b.value&&a.steps==b.steps&&a.pc==b.pc);
  }
 }
 {uint32_t x=6;y1f_result z=y1_factorial_flow(&x,1,1000);assert(z.status==Y1F_OK&&z.value==720);}
 return 0;
}
C
"$cc" -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$lib" "$work/factorial.c" "$work/harness.c" -o "$work/harness"
"$work/harness"
