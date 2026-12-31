/* Configurable single-line shebang parsing. Unlike kernel emulation this
 * requires a complete newline-terminated line and rejects embedded controls. */
#ifndef MULIB_SHEBANG_LINE_H
#define MULIB_SHEBANG_LINE_H
#include "mulib-shebang-header.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {mulib_shebang_span interpreter,argument;size_t body_offset;} mulib_shebang_line;
static inline int mulib_shebang_parse_line(const void *src,size_t bytes,const char *magic,
 size_t max_line,int absolute_path,mulib_shebang_line *out){
 if(!src||!magic||!*magic||!max_line||!out)return MULIB_SBANG_INVALID;
 size_t n=bytes<max_line?bytes:max_line,at=0,m=strlen(magic);
 if(bytes<m||memcmp(src,magic,m))return MULIB_SBANG_NOMATCH;
 mulib_shebang_span line;
 if(!mulib_shebang_line_((const char *)src,n,&at,&line))return bytes>=max_line?MULIB_SBANG_LIMIT:MULIB_SBANG_INVALID;
 if(line.n<m)return MULIB_SBANG_INVALID;
 line.p+=m;line.n-=m;line=mulib_sbang_trim(line);
 size_t i=0;while(i<line.n&&!mulib_sbang_blank((unsigned char)line.p[i]))i++;
 mulib_shebang_span name={line.p,i},arg={line.p+i,line.n-i};
 if(!name.n||(absolute_path?(name.p[0]!='/'||name.n==1):!mulib_sbang_name(name)))return MULIB_SBANG_INVALID;
 arg=mulib_sbang_trim(arg);mulib_shebang_line v={name,arg,at};*out=v;return 0;
}
#ifdef __cplusplus
}
#endif
#endif
