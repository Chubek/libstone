#include <archcompute/compute.hpp>
#include <sys/wait.h>
#include <unistd.h>
#include <iostream>
#include <stdexcept>
using namespace archcompute;
void check(bool v){if(!v)throw std::runtime_error("IPC test failure");}
int main(){
    int req[2],reply[2];check(pipe(req)==0&&pipe(reply)==0);
    pid_t pid=fork();check(pid>=0);
    if(pid==0){
        close(req[1]);close(reply[0]);
        try{ipc_serve(req[0],reply[1],simd_cpu(),1024,5000);_exit(0);}catch(...){_exit(1);}
    }
    close(req[0]);close(reply[1]);
    {
        auto r=scalar_cpu().resource;r.id="worker.remote";r.domain="worker.remote";r.max_words=17;
        Engine e;e.add(ipc_provider(r,reply[0],req[1],5000));
        close(reply[0]);close(req[1]);
        auto p=parse_program("computeir 1\ninput a u32 113\ninput b u32 113\nlet c add a b\nlet d sum c\noutput d\n");
        Options o;o.only_resource=r.id;o.tile_words=19;
        auto result=e.run(p,e.plan(p,o),{{"a",Words(113,7)},{"b",Words(113,8)}},o);check(result.outputs.at("d").words[0]==113*15);
    }
    int status=0;check(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    // Broken pipe must throw, not kill the caller with SIGPIPE.
    check(pipe(req)==0&&pipe(reply)==0);close(req[0]);close(reply[1]);bool failed=false;
    try{auto r=scalar_cpu().resource;r.id="dead";r.domain="dead";(void)ipc_provider(r,reply[0],req[1],50);}catch(...){failed=true;}
    close(req[1]);close(reply[0]);check(failed);std::cout<<"IPC real forked peer, negotiation, tiled dispatch, reduction, broken-pipe checks passed\n";
}
