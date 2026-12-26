/* SPDX-License-Identifier: MIT
 * @file mulib-music-scala.h
 * Parse Scala SCL scales (cents or ratios) and KBM integer mapping entries.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSIC_SCALA_H
#define MULIB_MUSIC_SCALA_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>
#include <stdlib.h>
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
static inline const char *mulib_music_scala_line(const char *p,char *line,size_t cap){
    while(*p){size_t n=0;bool too_long=false;while(*p&&*p!='\n'){if(n+1<cap)line[n++]=*p;else too_long=true;++p;}if(*p)++p;line[n]=0;char *s=line;while(isspace((unsigned char)*s))++s;if(*s&&*s!='!'){if(too_long)return NULL;memmove(line,s,strlen(s)+1);return p;}}return NULL;
}
static inline bool mulib_music_scala_ratio(const char *p,double *out){
    char *end;double a=strtod(p,&end);if(end==p||!isfinite(a))return false;
    bool cents=false;for(const char *i=p;i<end;i++)if(*i=='.')cents=true;
    if(*end=='/'){const char *q=end+1;double b=strtod(q,&end);if(end==q||!isfinite(b)||b<=0)return false;a/=b;}else if(cents)a=exp2(a/1200);
    if(!(a>0)||!isfinite(a)||(*end&&!isspace((unsigned char)*end)&&*end!='!'))return false;
    *out=a;return true;
}
static inline bool mulib_music_scala_scl(const char *text,double *ratios,size_t cap,size_t *count,double *period){
    char line[256],*e;const char *p=mulib_music_scala_line(text,line,sizeof line);if(!p)return false;p=mulib_music_scala_line(p,line,sizeof line);if(!p)return false;
    long n=strtol(line,&e,10);if(e==line||n<1||(unsigned long)n>cap)return false;ratios[0]=1;
    for(long i=1;i<=n;i++){double r;p=mulib_music_scala_line(p,line,sizeof line);if(!p||!mulib_music_scala_ratio(line,&r))return false;if(i==n)*period=r;else ratios[i]=r;}
    *count=(size_t)n;return true;
}
static inline bool mulib_music_scala_kbm_entry(const char *p,int *out){char *end;if(*p=='x'||*p=='X'){*out=INT_MIN;return true;}long x=strtol(p,&end,10);if(end==p||x<=INT_MIN||x>INT_MAX)return false;*out=(int)x;return true;}
typedef struct{int size,first,last,middle,reference,degree;double hz;int *mapping;size_t capacity;}mulib_music_scala_kbm;
static inline bool mulib_music_scala_kbm_parse(const char *text,mulib_music_scala_kbm *out){
    char line[256],*end;int values[6];const char *p=text;double hz=0;
    for(unsigned i=0;i<7;i++){
        p=mulib_music_scala_line(p,line,sizeof line);if(!p)return false;
        if(i==5){hz=strtod(line,&end);if(end==line||!isfinite(hz)||hz<=0)return false;}
        else{long v=strtol(line,&end,10);if(end==line||v<INT_MIN||v>INT_MAX)return false;values[i==6?5:i]=(int)v;}
    }
    if(values[0]<0||(size_t)values[0]>out->capacity||values[1]<0||values[2]>127||values[1]>values[2]||values[3]<0||values[3]>127||values[4]<0||values[4]>127||values[5]<0)return false;
    for(int i=0;i<values[0];i++){p=mulib_music_scala_line(p,line,sizeof line);if(!p||!mulib_music_scala_kbm_entry(line,out->mapping+i))return false;}
    out->size=values[0];out->first=values[1];out->last=values[2];out->middle=values[3];out->reference=values[4];out->degree=values[5];out->hz=hz;return true;
}
static inline bool mulib_music_scala_kbm_degree(const mulib_music_scala_kbm *k,int midi,int64_t *degree){
    if(midi<k->first||midi>k->last)return false;
    int64_t d=(int64_t)midi-k->middle;if(!k->size){*degree=d;return true;}
    int64_t q=d/k->size,r=d%k->size;if(r<0){r+=k->size;--q;}int x=k->mapping[r];if(x==INT_MIN)return false;*degree=q*k->degree+x;return true;
}
#ifdef __cplusplus
}
#endif
#endif
