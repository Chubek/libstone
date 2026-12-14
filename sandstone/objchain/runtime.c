#define _POSIX_C_SOURCE 200809L
#include "objchain.h"
#include <errno.h>
#include <spawn.h>
#include <string.h>
#include <sys/wait.h>

extern char **environ;
int oc_host_link(const char *tool,char *const *args,OcError *e) {
    pid_t pid; int status;
    int err=posix_spawnp(&pid,tool,NULL,NULL,args,environ);
    if(err) return oc_error(e,"%s: %s",tool,strerror(err));
    while(waitpid(pid,&status,0)<0) {
        if(errno!=EINTR) return oc_error(e,"waitpid: %s",strerror(errno));
    }
    if(WIFEXITED(status) && WEXITSTATUS(status)==0) return 0;
    if(WIFEXITED(status)) return oc_error(e,"%s exited %d",tool,WEXITSTATUS(status));
    if(WIFSIGNALED(status)) return oc_error(e,"%s terminated by signal %d",tool,WTERMSIG(status));
    return oc_error(e,"%s did not exit normally",tool);
}
