#define _POSIX_C_SOURCE 200809L
#include <machina/machina.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"SDK check failed at %d: %s\n",__LINE__,machina_last_error()); return 1; } } while(0)
int main(void) {
    CHECK(machina_abi_version()==1);
    machina_project *p=machina_project_open("examples/while/project.mvm");
    CHECK(p);
    machina_program *b=machina_compile(p,"let x=6; put 1,x*7; return read(1);");
    CHECK(b);
    CHECK(!machina_compile(p,"no valid syntax"));
    CHECK(*machina_last_error());
    machina_program *trap=machina_compile(p,"return 1/0;");
    CHECK(trap && !*machina_last_error());
    machina_project_close(p);
    machina_execution *e=machina_execution_new(b);
    CHECK(e);
    machina_program_free(b);
    machina_snapshot s;
    CHECK(machina_execution_run(e,(machina_tier)127,1)==-1);
    CHECK(strcmp(machina_last_error(),"invalid tier")==0);
    CHECK(machina_execution_snapshot(e,&s)==0&&s.status==MACHINA_RUNNING&&s.steps==0&&s.pc==0);
    CHECK(!*machina_last_error());
    CHECK(machina_execution_run(e,MACHINA_REFERENCE,1)==0);
    CHECK(machina_execution_snapshot(e,&s)==0&&s.status==MACHINA_YIELDED&&s.steps==1&&s.pc==1);
    CHECK(machina_execution_run(e,MACHINA_OPTIMIZED,100)==0);
    CHECK(machina_execution_snapshot(e,&s)==0&&s.status==MACHINA_HALTED&&s.result==42);
    uint64_t v;
    CHECK(machina_execution_memory(e,1,&v)==0&&v==42);
    CHECK(machina_execution_slot(e,0,&v)==0&&v==6);
    CHECK(machina_execution_memory(e,99999,&v)==-1);
    machina_execution_free(e);

    e=machina_execution_new(trap);
    CHECK(e);
    machina_program_free(trap);
    CHECK(setenv("MACHINA_CXX","/dev/null/machina-c++",1)==0);
    CHECK(machina_execution_run(e,MACHINA_BASELINE,0)==0);
    CHECK(machina_execution_snapshot(e,&s)==0&&s.status==MACHINA_YIELDED&&s.steps==0&&s.pc==0);
    CHECK(machina_execution_run(e,MACHINA_BASELINE,1)==-1 && *machina_last_error());
    CHECK(machina_execution_snapshot(e,&s)==0&&s.status==MACHINA_YIELDED&&s.steps==0&&s.pc==0);
    CHECK(machina_execution_run(e,MACHINA_REFERENCE,100)==0);
    CHECK(machina_execution_snapshot(e,&s)==0&&s.status==MACHINA_TRAPPED&&s.error==MACHINA_DIVIDE_BY_ZERO);
    CHECK(machina_execution_run(e,MACHINA_OPTIMIZED,100)==0);
    machina_snapshot after;
    CHECK(machina_execution_snapshot(e,&after)==0&&after.status==s.status&&after.error==s.error
          &&after.steps==s.steps&&after.pc==s.pc&&after.stack_depth==s.stack_depth&&after.result==s.result);
    machina_execution_free(e);
    puts("PASS C embedding ABI");
    return 0;
}
