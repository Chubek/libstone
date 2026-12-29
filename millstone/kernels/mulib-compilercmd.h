/** @file mulib-compilercmd.h
 * @brief Conservative GCC/Clang argument classification with local fallback.
 * Define MULIB_IMPL_COMPILERCMD in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_COMPILERCMD_H
#define MULIB_COMPILERCMD_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum { MULIB_CC_LOCAL, MULIB_CC_COMPILE, MULIB_CC_PREPROCESS, MULIB_CC_LINK } mulib_compilercmd_kind;
typedef struct mulib_compilercmd { mulib_compilercmd_kind kind; const char *source,*output,*depfile; int dependencies; size_t source_index; } mulib_compilercmd;
/* argv includes compiler name; outputs borrow strings. Unknown/unsafe flags
 * deliberately classify LOCAL, rather than silently dropping them. */
int mulib_compilercmd_classify(size_t argc,const char *const *argv,mulib_compilercmd *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_COMPILERCMD) && !defined(MULIB_COMPILERCMD_IMPLEMENTED)
#define MULIB_COMPILERCMD_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
static int mulib_cc_prefix_(const char *s,const char *p){return !strncmp(s,p,strlen(p));}
static int mulib_cc_source_(const char *s){const char *ext=strrchr(s,'.');return ext&&(!strcmp(ext,".c")||!strcmp(ext,".cc")||!strcmp(ext,".cpp")||!strcmp(ext,".cxx")||!strcmp(ext,".C")||!strcmp(ext,".i")||!strcmp(ext,".ii"));}
int mulib_compilercmd_classify(size_t argc,const char *const *argv,mulib_compilercmd *out){
    if(!out||!argv||!argc||argc>4096||!argv[0]||!*argv[0])return -EINVAL;
    mulib_compilercmd r;memset(&r,0,sizeof r);int compile=0,preprocess=0,local=0;size_t sources=0;
    for(size_t i=1;i<argc;++i){const char *s=argv[i];if(!s||!*s)return -EINVAL;
        if(!strcmp(s,"-c"))compile=1;
        else if(!strcmp(s,"-E"))preprocess=1;
        else if(!strcmp(s,"-MD")||!strcmp(s,"-MMD"))r.dependencies=1;
        else if(!strcmp(s,"-MP")){}
        else if(!strcmp(s,"-o")||!strcmp(s,"-MF")||!strcmp(s,"-MT")||!strcmp(s,"-MQ")||!strcmp(s,"-I")||!strcmp(s,"-D")||!strcmp(s,"-U")||!strcmp(s,"-isystem")||!strcmp(s,"-iquote")||!strcmp(s,"-include")){
            if(i+1==argc||!argv[i+1]||!*argv[i+1])return -EINVAL;
            const char *arg=argv[++i];
            if(!strcmp(s,"-o")){if(r.output)local=1;r.output=arg;}
            else if(!strcmp(s,"-MF")){if(r.depfile)local=1;r.depfile=arg;}
            else if((!strcmp(s,"-I")||!strcmp(s,"-isystem")||!strcmp(s,"-iquote")||!strcmp(s,"-include"))&&!(mulib_rc_path_(arg)||!strcmp(arg,".")))local=1;
        }
        else if(mulib_cc_prefix_(s,"-o")&&s[2]){if(r.output)local=1;r.output=s+2;}
        else if(mulib_cc_prefix_(s,"-MF")&&s[3]){if(r.depfile)local=1;r.depfile=s+3;}
        else if(mulib_cc_prefix_(s,"-I")&&s[2]){if(!mulib_rc_path_(s+2)&&strcmp(s+2,"."))local=1;}
        else if((mulib_cc_prefix_(s,"-D")||mulib_cc_prefix_(s,"-U"))&&s[2]){}
        else if(!strcmp(s,"-O")||!strcmp(s,"-O0")||!strcmp(s,"-O1")||!strcmp(s,"-O2")||!strcmp(s,"-O3")||!strcmp(s,"-Os")||!strcmp(s,"-Og")||!strcmp(s,"-Oz")||!strcmp(s,"-g")||!strcmp(s,"-g0")||!strcmp(s,"-g1")||!strcmp(s,"-g2")||!strcmp(s,"-g3")||
            !strcmp(s,"-Wall")||!strcmp(s,"-Wextra")||!strcmp(s,"-Werror")||!strcmp(s,"-Wpedantic")||!strcmp(s,"-pedantic")||
            !strcmp(s,"-pthread")||!strcmp(s,"-pipe")||!strcmp(s,"-fPIC")||!strcmp(s,"-fpic")||!strcmp(s,"-fPIE")||!strcmp(s,"-fno-exceptions")||!strcmp(s,"-fno-rtti")||mulib_cc_prefix_(s,"-std=")){}
        else if(s[0]!='-'&&s[0]!='@'&&mulib_cc_source_(s)){r.source=s;r.source_index=i;++sources;}
        else local=1;
    }
    if(!compile&&!preprocess){r.kind=local?MULIB_CC_LOCAL:MULIB_CC_LINK;}
    else if(preprocess&&!compile&&!local){r.kind=MULIB_CC_PREPROCESS;}
    else if(compile&&!preprocess&&!local&&sources==1&&r.output&&mulib_rc_path_(r.source)&&mulib_rc_path_(r.output)&&
            (!r.dependencies||(r.depfile&&mulib_rc_path_(r.depfile)&&strcmp(r.depfile,r.output)))&&(!r.depfile||r.dependencies)&&strcmp(r.source,r.output)&&(!r.depfile||strcmp(r.source,r.depfile)))r.kind=MULIB_CC_COMPILE;
    else r.kind=MULIB_CC_LOCAL;
    *out=r;return 0;
}
#endif
