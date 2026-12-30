#define MULIB_IMPL_SERIALFRAME
#include "mulib-serialframe.h"
#include <assert.h>
int main(void) {
uint8_t b[2];mulib_serialframe_state s={b,2,0,'\n',0};size_t n;assert(mulib_serialframe_feed(&s,'a',&n)==0);assert(mulib_serialframe_feed(&s,'\n',&n)==1&&n==1&&b[0]=='a');mulib_serialframe_feed(&s,'a',&n);mulib_serialframe_feed(&s,'b',&n);mulib_serialframe_feed(&s,'c',&n);assert(mulib_serialframe_feed(&s,'\n',&n)==-1);

uint8_t in[]={0,1,192,219,0}, enc[20],dec[5];size_t len,got;
assert(mulib_serialframe_cobs_encode(in,sizeof in,enc,sizeof enc,&len));
assert(mulib_serialframe_cobs_decode(enc,len,dec,sizeof dec,&got)&&got==sizeof in&&!memcmp(in,dec,got));
assert(mulib_serialframe_slip_encode(in,sizeof in,enc,sizeof enc,&len));
assert(mulib_serialframe_slip_decode(enc,len,dec,sizeof dec,&got)&&got==sizeof in&&!memcmp(in,dec,got));
assert(!mulib_serialframe_slip_decode(enc,len-1,dec,sizeof dec,&got));

return 0;
}
