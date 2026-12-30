/** @file mulib-asmstring.h
 * @brief Decode assembly quoted byte strings with checked escapes.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ASMSTRING_H
#define MULIB_ASMSTRING_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Supported escapes: \\, \', \", \n, \r, \t, \0, \xHH (exactly two hex digits).
 * NULL output queries decoded length; no implicit NUL. Input/output disjoint.
 * Invalid input or insufficient capacity leaves output and count unchanged. */
static inline int mulib_asmstring_hex(unsigned char c)
{
    if(c>='0'&&c<='9') return c-'0';
    if(c>='a'&&c<='f') return c-'a'+10;
    if(c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
static inline int mulib_asmstring_pass(const char *s,size_t n,unsigned char *out,size_t *count)
{
    size_t k=0;
    for(size_t i=1;i<n-1;++i) {
        unsigned char c=(unsigned char)s[i];
        if(c==(unsigned char)s[0]||c=='\n'||c=='\r'||!c) return 0;
        if(c=='\\') {
            if(++i>=n-1) return 0;
            c=(unsigned char)s[i];
            switch(c) {
                case 'n': c='\n'; break; case 'r': c='\r'; break;
                case 't': c='\t'; break; case '0': c=0; break;
                case '\\': case '\'': case '"': break;
                case 'x': {
                    int a,b;
                    if(n-1-i<3) return 0;
                    a=mulib_asmstring_hex((unsigned char)s[++i]);
                    b=mulib_asmstring_hex((unsigned char)s[++i]);
                    if(a<0||b<0) return 0;
                    c=(unsigned char)(a*16+b); break;
                }
                default: return 0;
            }
        }
        if(out) out[k]=c;
        ++k;
    }
    *count=k; return 1;
}
static inline int mulib_asmstring_decode(const char *s,size_t n,unsigned char *out,size_t cap,size_t *count)
{
    size_t k;
    if(!s||!count||n<2||(s[0]!='\''&&s[0]!='"')||s[n-1]!=s[0]||
       !mulib_asmstring_pass(s,n,NULL,&k)||(out&&k>cap)) return 0;
    if(out && !mulib_asmstring_pass(s,n,out,&k)) return 0;
    *count=k; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
