#include <libevt/frooty.h>

#include <stdio.h>
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr,"%d: %s (%s)\n",__LINE__,#expr,diagnostic); return 1; \
} } while (0)

struct observations {
    unsigned calls;
    int valid;
    int abort;
};

static int timer(const evt_frooty_event* event,void* data){
    struct observations* result=data;
    ++result->calls;
    result->valid &= event->kind==EVT_FROOTY_TIMER && strcmp(event->name,"tick")==0 &&
        strcmp(event->payload,"fired")==0 && event->time_ms==result->calls &&
        event->observed_ms==event->time_ms && event->status==EVT_OK && event->events==0;
    return result->abort;
}

#ifndef _WIN32
static int ready(const evt_frooty_event* event,void* data){
    struct observations* result=data;
    ++result->calls;
    result->valid &= event->kind==EVT_FROOTY_WORKER && strcmp(event->name,"input")==0 &&
        strcmp(event->payload,"ready")==0 && event->observed_ms==event->time_ms &&
        event->status==EVT_OK && (event->events&EVT_READABLE)!=0;
    return result->abort;
}
#endif

int main(void){
    const char source[]="run 2; timer tick every 1 priority 0 emit fired;";
    char diagnostic[160]={0};
    evt_frooty_program* program=NULL;
    CHECK(evt_frooty_compile(source,sizeof source-1,&program,diagnostic,sizeof diagnostic)==EVT_OK);
    CHECK(program && !*diagnostic);
    struct observations result={0,1,0};
    CHECK(evt_frooty_execute(program,EVT_VIRTUAL,NULL,0,timer,&result,diagnostic,sizeof diagnostic)==EVT_OK);
    CHECK(result.calls==2 && result.valid);
    result=(struct observations){0,1,1};
    CHECK(evt_frooty_execute(program,EVT_VIRTUAL,NULL,0,timer,&result,diagnostic,sizeof diagnostic)==EVT_ECALLBACK);
    CHECK(result.calls==1 && result.valid && *diagnostic);
    evt_frooty_program_free(program);
    CHECK(evt_frooty_compile("bad",3,&program,diagnostic,sizeof diagnostic)==EVT_EINVAL);
    CHECK(!program && *diagnostic);
#ifndef _WIN32
    const char worker[]="run 100; worker input poll channel readable emit ready;";
    CHECK(evt_frooty_compile(worker,sizeof worker-1,&program,diagnostic,sizeof diagnostic)==EVT_OK);
    CHECK(evt_frooty_execute(program,EVT_NATIVE,NULL,0,NULL,NULL,diagnostic,sizeof diagnostic)==EVT_EINVAL);
    CHECK(strstr(diagnostic,"unbound descriptor: channel")!=NULL);
    int pipefd[2];
    CHECK(pipe(pipefd)==0);
    const evt_frooty_binding binding={"channel",pipefd[0]};
    CHECK(write(pipefd[1],"ab",2)==2);
    result=(struct observations){0,1,1};
    CHECK(evt_frooty_execute(program,EVT_VIRTUAL,&binding,1,ready,&result,diagnostic,sizeof diagnostic)==EVT_ENOTSUP);
    CHECK(evt_frooty_execute(program,EVT_NATIVE,&binding,1,ready,&result,diagnostic,sizeof diagnostic)==EVT_ECALLBACK);
    CHECK(result.calls==1 && result.valid);
    result=(struct observations){0,1,0};
    CHECK(evt_frooty_execute(program,EVT_NATIVE,&binding,1,ready,&result,diagnostic,sizeof diagnostic)==EVT_OK);
    CHECK(result.calls==1 && result.valid);
    char bytes[2];
    CHECK(read(pipefd[0],bytes,sizeof bytes)==2 && memcmp(bytes,"ab",2)==0);
    CHECK(close(pipefd[0])==0 && close(pipefd[1])==0);
    evt_frooty_program_free(program);
#endif
    return 0;
}
