#ifndef XTL_AOT_SCRIPT_H
#define XTL_AOT_SCRIPT_H
#include "xtl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void aot_string(FILE *out,const char *s,size_t n) {
    fputc('"',out);
    for(size_t i=0;i<n;i++) {
        unsigned char c=(unsigned char)s[i];
        if(c<32 || c>=127 || c=='?' || c=='"' || c=='\\') fprintf(out,"\\%03o",(unsigned)c);
        else fputc(c,out);
        if(i%48==47 && i+1<n) fputs("\"\n\"",out);
    }
    fputc('"',out);
}
static int aot_script_emit(FILE *out,const Xtl_Script *s) {
    fputs("/* Xtl AOT: pre-parsed Tcl commands, native C control flow. */\n#include <xtl.h>\n#include <stdio.h>\n",out);
    for(size_t i=0;i<s->ncmds;i++) {
        const Xtl_Command *c=&s->cmds[i];
        if(!c->nwords)continue;
        for(size_t j=0;j<c->nwords;j++) {
            const Xtl_Word *w=&c->words[j];
            if(!w->nsegs)continue;
            fprintf(out,"static Xtl_WordSeg seg_%zu_%zu[]={\n",i,j);
            for(size_t k=0;k<w->nsegs;k++) {
                const Xtl_WordSeg *g=&w->segs[k];
                fprintf(out,"{%d,",(int)g->kind);aot_string(out,g->text,g->len);
                fprintf(out,",%zu,{NULL,%d,%d}},\n",g->len,g->loc.line,g->loc.column);
            }
            fputs("};\n",out);
        }
        fprintf(out,"static Xtl_Word words_%zu[]={\n",i);
        for(size_t j=0;j<c->nwords;j++) {
            const Xtl_Word *w=&c->words[j];
            if(w->nsegs)fprintf(out,"{seg_%zu_%zu",i,j);
            else fputs("{NULL",out);
            fprintf(out,",%zu,%zu,{NULL,%d,%d},%d,%d},\n",w->nsegs,w->nsegs,w->loc.line,w->loc.column,w->allBraced,w->isExpand);
        }
        fprintf(out,"};\nstatic const Xtl_Command cmd_%zu={words_%zu,%zu,%zu,{NULL,%d,%d}};\n",
            i,i,c->nwords,c->nwords,c->loc.line,c->loc.column);
    }
    fputs("static int entry(Xtl_Interp *ip,void *unused){int rc=XTL_OK;(void)ip;(void)unused;\n",out);
    for(size_t i=0;i<s->ncmds;i++)if(s->cmds[i].nwords)
        fprintf(out,"rc=Xtl_RunPreparedCommand(ip,&cmd_%zu); if(rc!=XTL_OK)return rc;\n",i);
    fputs("return rc;}\n"
          "static int setglobal(Xtl_Interp*ip,const char*n,Xtl_Obj*v){if(!v)return XTL_ERROR;int rc=Xtl_SetVar(ip,n,v,XTL_GLOBAL_ONLY);Xtl_DecrRefCount(v);return rc;}\n"
          "int main(int argc,char**argv){Xtl_Interp*ip=Xtl_CreateInterp();if(!ip)return 99;int rc=XTL_OK;Xtl_Obj*l=Xtl_NewStringObj(\"\",0);"
          "if(!l)rc=XTL_ERROR;for(int i=1;i<argc&&rc==XTL_OK;i++){Xtl_Obj*v=Xtl_NewStringObj(argv[i],-1);"
          "rc=v?Xtl_ListObjAppendElement(ip,l,v):XTL_ERROR;Xtl_DecrRefCount(v);}"
          "if(rc==XTL_OK)rc=setglobal(ip,\"argv\",l);else Xtl_DecrRefCount(l);"
          "if(rc==XTL_OK)rc=setglobal(ip,\"argc\",Xtl_NewIntObj(argc-1));"
          "if(rc==XTL_OK)rc=setglobal(ip,\"argv0\",Xtl_NewStringObj(argv[0],-1));"
          "if(rc==XTL_OK)rc=setglobal(ip,\"tcl_interactive\",Xtl_NewIntObj(0));"
          "if(rc==XTL_OK)rc=Xtl_RunNativeBody(ip,entry,NULL);"
          "if(rc!=XTL_OK)fprintf(stderr,\"%s\\n\",Xtl_GetStringResult(ip));"
          "Xtl_DeleteInterp(ip);return rc==XTL_OK?0:1;}\n",out);
    return !ferror(out);
}
static int aot_script_file(const char *source,const char *destination) {
    FILE *f=fopen(source,"rb");
    if(!f){perror(source);return 1;}
    size_t n=0,cap=8192;char *buf=malloc(cap);
    if(!buf){fclose(f);return 1;}
    int ok=1;
    for(;;){
        if(n==cap){if(cap>=64u*1024u*1024u){ok=0;break;}cap*=2;char *p=realloc(buf,cap);if(!p){ok=0;break;}buf=p;}
        size_t r=fread(buf+n,1,cap-n,f);n+=r;
        if(!r){if(ferror(f))ok=0;break;}
    }
    fclose(f);
    if(!ok || memchr(buf,0,n)){free(buf);fputs("invalid or oversized script\n",stderr);return 1;}
    Xtl_Script s;char *err=NULL;Xtl_ScriptInit(&s);
    if(Xtl_ParseScript(buf,n,&s,&err)){
        fprintf(stderr,"%s\n",err?err:"parse error");Xtl_FreeParseError(err);Xtl_ScriptFree(&s);free(buf);return 1;
    }
    FILE *out=fopen(destination,"wb");
    ok=out && aot_script_emit(out,&s);
    if(out && fclose(out))ok=0;
    if(!out)perror(destination);
    Xtl_ScriptFree(&s);free(buf);return ok?0:1;
}
#endif
