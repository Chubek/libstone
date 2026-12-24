#include "sequentir/embed.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <errno.h>
/* Native libraries use exactly the same ABI as third-party extensions. */
#define CORE(fn,operation) static int fn(seq_context *c,const char *s,seq_sink out,void *u){return seq_core(c,operation,s,out,u);}
CORE(verify,"verify")
CORE(meta_function,"function")
CORE(serialize,"serialize")
CORE(analyze,"analyze")
CORE(rewrite,"rewrite")
CORE(compile,"compile")
CORE(schedule,"schedule")
CORE(run,"run")
CORE(symbols,"symbols")
CORE(externals,"externals")
CORE(cfg,"cfg")
CORE(resources,"resources")
CORE(layout,"layout")
CORE(alloc,"memory.allocate")
CORE(release,"memory.release")
CORE(used,"memory.used")
CORE(readmem,"memory.read")
CORE(writemem,"memory.write")
CORE(copymem,"memory.copy")
CORE(alignmem,"memory.align_up")
CORE(version,"version")
CORE(libraries,"libraries")
static int sink(seq_context *c,const char *s,seq_sink out,void *u){
    if(seq_send(c,s,strlen(s)))return 1;
    return out(u,s,strlen(s));
}
struct relay {seq_context *ctx;seq_sink out;void *user;};
static int relay_output(void *ptr,const char *s,size_t n){
    struct relay *r=(struct relay*)ptr;
    if(seq_send(r->ctx,s,n))return 1;
    return r->out(r->user,s,n);
}
static int meta_send(seq_context *c,const char *s,seq_sink out,void *u){
    struct relay r={c,out,u};return seq_core(c,"serialize",s,relay_output,&r);
}
static int meta_fragment(seq_context *c,const char *s,seq_sink out,void *u){
    const char prefix[]="sequent 1\n";size_t n=strlen(s);char *full;
    int status;
    if(n>8u*1024u*1024u)return 1;
    full=(char*)malloc(sizeof(prefix)+n);if(!full)return 1;
    memcpy(full,prefix,sizeof(prefix)-1);memcpy(full+sizeof(prefix)-1,s,n+1);
    status=seq_core(c,"serialize",full,out,u);free(full);return status;
}
static int text_length(seq_context *c,const char *s,seq_sink out,void *u){
    char b[40];int n;(void)c;n=snprintf(b,sizeof(b),"%zu",strlen(s));return n<0?1:out(u,b,(size_t)n);
}
/* Use ASCII whitespace explicitly, independent of the host locale. */
static int text_space(char ch){
    return ch==' '||ch=='\t'||ch=='\n'||ch=='\r'||ch=='\v'||ch=='\f';
}
/* Count Unicode scalar values, rejecting overlong, surrogate and out-of-range
 * encodings. The existing text.length remains a byte count. */
static int text_utf8_length(seq_context *c,const char *s,seq_sink out,void *u){
    const unsigned char *p=(const unsigned char*)s;
    size_t count=0;char b[40];int n;(void)c;
    while(*p){
        unsigned char a=*p++;
        if(a<0x80){}
        else if(a>=0xc2&&a<=0xdf){
            if(*p<0x80||*p>0xbf)return 1;
            ++p;
        }else if(a>=0xe0&&a<=0xef){
            unsigned char b1=*p;
            if(b1<0x80||b1>0xbf||(a==0xe0&&b1<0xa0)||(a==0xed&&b1>0x9f))return 1;
            ++p;if(*p<0x80||*p>0xbf)return 1;++p;
        }else if(a>=0xf0&&a<=0xf4){
            unsigned char b1=*p;
            if(b1<0x80||b1>0xbf||(a==0xf0&&b1<0x90)||(a==0xf4&&b1>0x8f))return 1;
            ++p;if(*p<0x80||*p>0xbf)return 1;
            ++p;if(*p<0x80||*p>0xbf)return 1;++p;
        }else return 1;
        ++count;
    }
    n=snprintf(b,sizeof(b),"%zu",count);return n<0?1:out(u,b,(size_t)n);
}
/* Trimming is deliberately ASCII-only and preserves all other bytes. */
static int text_trim(seq_context *c,const char *s,seq_sink out,void *u){
    const char *end;(void)c;
    while(text_space(*s))++s;
    end=s+strlen(s);
    while(end>s&&text_space(end[-1]))--end;
    return out(u,s,(size_t)(end-s));
}
static int math_sum(seq_context *c,const char *s,seq_sink out,void *u){
    uint32_t v=0;char *end;char b[40];int n;(void)c;
    while(*s){while(text_space(*s))++s;if(!*s)break;if(*s<'0'||*s>'9')return 1;
        errno=0;unsigned long x=strtoul(s,&end,10);if(errno||x>UINT32_MAX||end==s||(*end&&!text_space(*end)))return 1;v+=(uint32_t)x;s=end;}
    n=snprintf(b,sizeof(b),"%lu",(unsigned long)v);return n<0?1:out(u,b,(size_t)n);
}
static int popcount(seq_context *c,const char *s,seq_sink out,void *u){
    char *end;char b[40];unsigned long v;unsigned n=0;int len;(void)c;
    if(*s<'0'||*s>'9')return 1;
    errno=0;v=strtoul(s,&end,10);if(errno||*end||v>UINT32_MAX)return 1;
    while(v){v&=v-1;++n;}len=snprintf(b,sizeof(b),"%u",n);return len<0?1:out(u,b,(size_t)len);
}
int seq_register_stdlib(seq_context *c){
    static const struct {const char *name;seq_native fn;} exports[]={
        {"std.meta.parse",serialize},{"std.meta.function",meta_function},{"std.meta.fragment",meta_fragment},{"std.meta.send",meta_send},
        {"std.sink.write",sink},{"std.verify.check",verify},{"std.serialize.encode",serialize},
        {"std.deserialize.decode",serialize},{"std.analysis.facts",analyze},{"std.rewrite.fold",rewrite},
        {"std.target.compile",compile},{"std.schedule.list",schedule},{"std.eval.run",run},
        {"std.symbols.list",symbols},{"std.interop.list",externals},{"std.cfg.edges",cfg},
        {"std.linear.resources",resources},{"std.type.layout",layout},{"std.memory.allocate",alloc},
        {"std.memory.release",release},{"std.memory.used",used},{"std.memory.read",readmem},{"std.memory.write",writemem},
        {"std.version.get",version},{"std.library.list",libraries},{"std.text.length",text_length},
        {"std.math.sum",math_sum},{"std.bits.popcount",popcount},
        {"std.text.utf8_length",text_utf8_length},{"std.text.trim",text_trim},
        {"std.memory.copy",copymem},{"std.memory.align_up",alignmem}
    };
    size_t i;for(i=0;i<sizeof(exports)/sizeof(exports[0]);++i)if(seq_register(c,exports[i].name,exports[i].fn))return 1;
    return 0;
}
