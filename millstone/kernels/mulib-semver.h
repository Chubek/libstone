/**
 * @file mulib-semver.h
 * @brief Semantic version triplet parsing and numeric precedence comparison.
 * @defgroup mulib_semver MuLIB semver
 * @{
 * @details Implements `MAJOR.MINOR.PATCH` only. Prerelease tags and build
 * metadata from the complete SemVer 2.0 specification are not supported.
 * @par Integration
 * In exactly one translation unit define MULIB_IMPL_SEMVER before including
 * this file. Other translation units may include it without the implementation
 * switch.
 * @par Portability
 * ISO C11, C++17 compatible C linkage. All allocations use the C standard
 * library.
 * @}
 */
#ifndef MULIB_SEMVER_H
#define MULIB_SEMVER_H
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __cplusplus
extern "C"
{
#endif

  /** @brief Semantic version triplet parsing and numeric precedence
   * comparison. */
  typedef struct mulib_semver
  {
    unsigned major, minor, patch;
  } mulib_semver_t;
  /** @brief Parse three unsigned decimal components without signs, whitespace
   * or leading zeroes. Overflow and trailing data fail without modifying out.
   * No prerelease/build syntax.
   */
  int mulib_semver_parse (const char *source, mulib_semver_t *out);
  /** @brief mulib semver compare; see manual/mulib-semver.md for contracts and
   * examples. */
  int mulib_semver_compare (mulib_semver_t a, mulib_semver_t b);

#ifdef __cplusplus
}
#endif
#endif /* MULIB_SEMVER_H */

#if defined(MULIB_IMPL_SEMVER) && !defined(MULIB_SEMVER_IMPLEMENTED)
#define MULIB_SEMVER_IMPLEMENTED
#ifdef __cplusplus
extern "C"
{
#endif
  int
  mulib_semver_parse (const char *s, mulib_semver_t *out)
  {
    unsigned parts[3];
    if (!s || !out)
      return 0;
    for (unsigned i = 0; i < 3; ++i)
      {
        const char *begin = s;
        unsigned value = 0;
        if (*s < '0' || *s > '9')
          return 0;
        do
          {
            unsigned digit = (unsigned)(*s - '0');
            if (value > (UINT_MAX - digit) / 10)
              return 0;
            value = value * 10 + digit;
            ++s;
          }
        while (*s >= '0' && *s <= '9');
        if (s - begin > 1 && *begin == '0')
          return 0;
        parts[i] = value;
        if (i < 2)
          {
            if (*s != '.')
              return 0;
            ++s;
          }
        else if (*s)
          return 0;
      }
    *out = (mulib_semver_t){ parts[0], parts[1], parts[2] };
    return 1;
  }
  int
  mulib_semver_compare (mulib_semver_t a, mulib_semver_t b)
  {
    if (a.major != b.major)
      return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)
      return a.minor < b.minor ? -1 : 1;
    return a.patch == b.patch ? 0 : a.patch < b.patch ? -1 : 1;
  }
#ifdef __cplusplus
}
#endif
#endif /* implementation */

/* Additive distribution SDK extensions. */
#ifndef MULIB_SEMVER_DISTRO_EXT
#define MULIB_SEMVER_DISTRO_EXT
#ifdef __cplusplus
extern "C" {
#endif
/* Full SemVer syntax; identifier spans borrow source. Numeric core remains
 * bounded by unsigned, as for the original triplet API. */
typedef struct {mulib_semver_t core;const char *pre,*build;size_t pre_len,build_len;} mulib_semver_full_t;
static inline int mulib_semver_ident_(const char **p,int pre){
 const char *s=*p;
 for(;;){const char *start=s;int numeric=1;
  while((*s>='0'&&*s<='9')||(*s>='a'&&*s<='z')||(*s>='A'&&*s<='Z')||*s=='-'){
   if(*s<'0'||*s>'9') numeric=0;
   s++;
  }
  if(start==s||(pre&&numeric&&s-start>1&&*start=='0')) return 0;
  if(*s!='.') break;
  s++;
 }
 *p=s;return 1;
}
static inline int mulib_semver_parse_full(const char *s,mulib_semver_full_t *out){
 if(!s||!out) return 0;
 size_t n=strcspn(s,"-+");char core[3*sizeof(unsigned)*3+3];
 if(!n||n>=sizeof(core)) return 0;
 memcpy(core,s,n);core[n]=0;
 mulib_semver_full_t v;memset(&v,0,sizeof(v));
 if(!mulib_semver_parse(core,&v.core)) return 0;
 s+=n;if(*s=='-'){v.pre=++s;if(!mulib_semver_ident_(&s,1)) return 0;v.pre_len=(size_t)(s-v.pre);}
 if(*s=='+'){v.build=++s;if(!mulib_semver_ident_(&s,0)) return 0;v.build_len=(size_t)(s-v.build);}
 if(*s) return 0;
 *out=v;return 1;
}
static inline int mulib_semver_compare_full(mulib_semver_full_t a,mulib_semver_full_t b){
 int c=mulib_semver_compare(a.core,b.core);if(c) return c;
 if(!a.pre_len||!b.pre_len) return a.pre_len==b.pre_len?0:a.pre_len?-1:1;
 size_t i=0,j=0;
 while(i<a.pre_len&&j<b.pre_len){
  size_t x=i,y=j;int an=1,bn=1;
  while(x<a.pre_len&&a.pre[x]!='.'){if(a.pre[x]<'0'||a.pre[x]>'9')an=0;x++;}
  while(y<b.pre_len&&b.pre[y]!='.'){if(b.pre[y]<'0'||b.pre[y]>'9')bn=0;y++;}
  size_t al=x-i,bl=y-j;
  if(an!=bn) return an?-1:1;
  if(an&&al!=bl) return al<bl?-1:1;
  c=memcmp(a.pre+i,b.pre+j,al<bl?al:bl);if(c) return c<0?-1:1;
  if(al!=bl) return al<bl?-1:1;
  i=x<a.pre_len?x+1:x;j=y<b.pre_len?y+1:y;
 }
 return (i<a.pre_len)-(j<b.pre_len);
}
#ifdef __cplusplus
}
#endif
#endif
