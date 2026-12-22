#ifndef XTL_AOT_INTEGER_H
#define XTL_AOT_INTEGER_H
#include "pipeline.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <limits.h>
/* Canonical integer grammar avoids Tcl radix and float ambiguities. */
static int aot_decimal(const char *s) {
    if (!s || !*s) return 0;
    if (*s == '-') ++s;
    if (!*s || (*s=='0' && s[1])) return 0;
    while (*s) { if (*s<'0' || *s>'9') return 0; ++s; }
    return 1;
}
static int aot_emit(FILE *out, const Xtl_ILUnit *u, FILE *diagnostic) {
    const char **names = calloc(u->count, sizeof *names);
    if (!names) return 0;
    size_t count = 0;
    int valid = u->resultTemp >= 0;
    for (size_t i=0; valid && i<u->count; ++i) {
        const Xtl_ILInsn *in=&u->insns[i];
        switch (in->op) {
        case XTL_IL_CONST: valid=aot_decimal(in->text); break;
        case XTL_IL_LOADVAR: {
            size_t k=0; while(k<count && strcmp(names[k],in->text)) ++k;
            if(k==count) names[count++]=in->text;
            break;
        }
        case XTL_IL_ADD: case XTL_IL_SUB: case XTL_IL_MUL:
        case XTL_IL_DIV: case XTL_IL_MOD: case XTL_IL_AND:
        case XTL_IL_OR: case XTL_IL_XOR: case XTL_IL_DONE: break;
        default: valid=0;
        }
    }
    if (!valid) { free(names); return 0; }
    if (diagnostic) {
        fputs("argument order:",diagnostic);
        for(size_t i=0;i<count;++i) fprintf(diagnostic," %s",names[i]);
        fputc('\n',diagnostic);
    }
    fputs("/* Xtl AOT: checked native signed-long arithmetic; no Tcl evaluator. */\n"
          "#include <stdio.h>\n#include <stdlib.h>\n#include <limits.h>\n#include <errno.h>\n"
          "static int parse(const char*s,long*v){const char*p=s;if(*p=='-')++p;"
          "if(!*p||(*p=='0'&&p[1]))return 0;for(;*p;++p)if(*p<'0'||*p>'9')return 0;"
          "char*e;errno=0;*v=strtol(s,&e,10);return !errno&&!*e;}\n"
          "static int op(char k,long a,long b,long*r){switch(k){"
          "case '+':if((b>0&&a>LONG_MAX-b)||(b<0&&a<LONG_MIN-b))return 0;*r=a+b;return 1;"
          "case '-':if((b<0&&a>LONG_MAX+b)||(b>0&&a<LONG_MIN+b))return 0;*r=a-b;return 1;"
          "case '*':if(a>0){if(b>LONG_MAX/a||b<LONG_MIN/a)return 0;}"
          "else if(a<0){if((b>0&&a<LONG_MIN/b)||(b<0&&b<LONG_MAX/a))return 0;}*r=a*b;return 1;"
          "case '/':case '%':{if(!b||(a==LONG_MIN&&b==-1))return 0;"
          "long q=a/b,s=a%b;if(s&&((s<0)!=(b<0))){--q;s+=b;}*r=k=='/'?q:s;return 1;}"
          "case '&':*r=a&b;return 1;case '|':*r=a|b;return 1;case '^':*r=a^b;return 1;"
          "default:return 0;}}\n",out);
    fprintf(out,"int main(int argc,char**argv){long t[%d]={0};(void)argv;(void)op;(void)parse;\n",u->numTmps);
    fprintf(out,"if(argc!=%zu){fputs(\"wrong number of arguments\\n\",stderr);return 2;}\n",count+1);
    for (size_t i=0;i<u->count;++i) {
        const Xtl_ILInsn *in=&u->insns[i];
        if(in->op==XTL_IL_CONST) fprintf(out,"if(!parse(\"%s\",&t[%d]))goto range;\n",in->text,in->dst);
        else if(in->op==XTL_IL_LOADVAR) {
            size_t k=0; while(strcmp(names[k],in->text))++k;
            fprintf(out,"if(!parse(argv[%zu],&t[%d]))goto range;\n",k+1,in->dst);
        } else if(in->op!=XTL_IL_DONE) {
            char op=Xtl_ILArithmeticChar(in->op);
            fprintf(out,"if(!op('%c',t[%d],t[%d],&t[%d]))goto range;\n",op,in->src1,in->src2,in->dst);
        }
    }
    fprintf(out,"printf(\"%%ld\\n\",t[%d]);return 0;\nrange:fputs(\"outside native integer subset\\n\",stderr);return 3;}\n",u->resultTemp);
    free(names); return !ferror(out);
}
#endif
