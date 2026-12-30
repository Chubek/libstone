/* Incremental delimiter framing with overflow resynchronization.
 * Define MULIB_IMPL_SERIALFRAME in exactly one C translation unit.
 * See manual/mulib-serialframe.md for scope and ownership.
 */
#ifndef MULIB_SERIALFRAME_H
#define MULIB_SERIALFRAME_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint8_t *buf;size_t cap,len;uint8_t delimiter;int dropping;} mulib_serialframe_state;
int mulib_serialframe_feed(mulib_serialframe_state *s,uint8_t b,size_t *frame_len);

int mulib_serialframe_cobs_encode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_serialframe_cobs_decode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_serialframe_slip_encode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);
int mulib_serialframe_slip_decode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used);

#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_SERIALFRAME) && !defined(MULIB_SERIALFRAME_IMPLEMENTED)
#define MULIB_SERIALFRAME_IMPLEMENTED
int mulib_serialframe_feed(mulib_serialframe_state *s,uint8_t b,size_t *frame_len){
    if(!s||!s->buf||!frame_len||s->len>s->cap)return -1;
    if(b==s->delimiter){
        if(s->dropping){
            s->dropping=0;
            s->len=0;
            return -1;
        }
        *frame_len=s->len;
        s->len=0;
        return 1;
    }
    if(s->dropping)return 0;
    if(s->len==s->cap){
        s->dropping=1;
        s->len=0;
        return 0;
    }
    s->buf[s->len++]=b;
    return 0;
}

int mulib_serialframe_cobs_encode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used)
{
    if((n&&!in)||!out||!used||!cap)return 0;
    size_t code=0,k=1;
    unsigned count=1;
    for(size_t i=0;i<n;i++){
        if(in[i]==0){out[code]=(uint8_t)count;if(k==cap)return 0;code=k++;count=1;}
        else{if(k==cap)return 0;out[k++]=in[i];count++;
            if(count==255){out[code]=255;if(k==cap)return 0;code=k++;count=1;}
        }
    }
    out[code]=(uint8_t)count;*used=k;return 1;
}
int mulib_serialframe_cobs_decode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used)
{
    if(!in||!n||!out||!used)return 0;
    size_t i=0,k=0;
    while(i<n){
        unsigned code=in[i++];
        if(!code||code-1>n-i||code-1>cap-k)return 0;
        for(unsigned j=1;j<code;j++){if(!in[i])return 0;out[k++]=in[i++];}
        if(code!=255&&i<n){if(k==cap)return 0;out[k++]=0;}
    }
    *used=k;return 1;
}
int mulib_serialframe_slip_encode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used)
{
    if((n&&!in)||!out||!used||cap<2)return 0;
    size_t k=0;out[k++]=192;
    for(size_t i=0;i<n;i++){
        if(in[i]==192||in[i]==219){if(cap-k<3)return 0;out[k++]=219;out[k++]=in[i]==192?220:221;}
        else{if(cap-k<2)return 0;out[k++]=in[i];}
    }
    out[k++]=192;*used=k;return 1;
}
int mulib_serialframe_slip_decode(const uint8_t *in,size_t n,uint8_t *out,size_t cap,size_t *used)
{
    if(!in||!out||!used||n<2||in[0]!=192||in[n-1]!=192)return 0;
    size_t k=0;
    for(size_t i=1;i<n-1;i++){
        unsigned v=in[i];
        if(v==192)return 0;
        if(v==219){if(++i>=n-1)return 0;v=in[i];if(v==220)v=192;else if(v==221)v=219;else return 0;}
        if(k==cap)return 0;
        out[k++]=(uint8_t)v;
    }
    *used=k;return 1;
}

#endif
