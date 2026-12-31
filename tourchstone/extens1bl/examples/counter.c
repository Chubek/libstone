#include "counterlib.h"
#include <stdio.h>
#include <string.h>
int main(void){
    int64_t counter=0;
    ex1_registry *r=ex1_registry_new();
    if(!r||counter_register(r,&counter)!=EX1_OK){ex1_registry_free(r);return 1;}
    const char *scripts[]={"return extens1bl('counter.add', 2)",
        "extens1bl('counter.add', 3)","extens1bl counter.add 5"};
    for(int language=EX1_CCAMR;language<=EX1_XTL;++language){
        if(!ex1_available((ex1_language)language))continue;
        ex1_session *s=NULL;
        if(ex1_open(r,(ex1_language)language,&s)!=EX1_OK){ex1_registry_free(r);return 1;}
        ex1_value result;
        const char *text=scripts[language-1];
        if(ex1_eval(s,text,strlen(text),&result)!=EX1_OK){
            fprintf(stderr,"%s\n",ex1_error(s));ex1_close(s);ex1_registry_free(r);return 1;
        }
        printf("backend %d: counter = %lld\n",language,(long long)counter);
        ex1_close(s);
    }
    ex1_registry_free(r);
    return 0;
}
