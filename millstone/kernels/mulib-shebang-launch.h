/* Explicit execution plans and optional POSIX direct interpreter spawning. */
#ifndef MULIB_SHEBANG_LAUNCH_H
#define MULIB_SHEBANG_LAUNCH_H
#include "mulib-shebang-argv.h"
#include "mulib-shebang-env.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
 const mulib_shebang_runtime *runtime;mulib_shebang_mode mode;
 const char *const *argv,*const *env;size_t argc,envc;
 mulib_shebang_limits limits;unsigned cache;
} mulib_shebang_launch_plan;
/* Build checked launch data. Scratch, registry and script bytes must outlive
 * plan. Distinct buffers and output arrays required. Never launches a child. */
static inline int mulib_shebang_prepare(const mulib_shebang_header *h,const mulib_shebang_runtime *r,size_t nr,
 const mulib_shebang_policy *policy,const mulib_shebang_invocation *inv,
 const char *const *base,size_t nb,const char *const *allow,size_t na,
 char *argbuf,size_t argcap,const char **argv,size_t argslots,
 char *envbuf,size_t envcap,const char **env,size_t envslots,mulib_shebang_launch_plan *plan){
 if(!plan)return MULIB_SBANG_INVALID;
 size_t selected,argc,envc;mulib_shebang_limits limits;
 int rc=mulib_shebang_check_policy(h,policy,&limits);if(rc)return rc;
 rc=mulib_shebang_resolve(h,r,nr,&selected);if(rc)return rc;
 rc=mulib_shebang_make_argv(r+selected,h,policy,inv,argbuf,argcap,argv,argslots,&argc);if(rc)return rc;
 rc=mulib_shebang_make_env(h,base,nb,allow,na,envbuf,envcap,env,envslots,&envc);if(rc)return rc;
 mulib_shebang_launch_plan p={r+selected,h->mode,argv,env,argc,envc,limits,h->cache};*plan=p;return 0;
}
/* Host backend must actually implement every required enforcement and mode.
 * Called only after construction; direct POSIX backend below rejects limits. */
typedef int (*mulib_shebang_backend)(void *,const mulib_shebang_launch_plan *);
static inline int mulib_shebang_execute(const mulib_shebang_launch_plan *p,mulib_shebang_backend run,void *ctx){
 if(!p||!p->runtime||!run||!p->argv||!p->argc||!p->env)return MULIB_SBANG_INVALID;
 return run(ctx,p);
}
#if defined(MULIB_SHEBANG_LAUNCH_POSIX)
#include <spawn.h>
#include <sys/wait.h>
#include <errno.h>
/* Launch only host-trusted interpreter paths on caller-trusted script files.
 * No PATH, shell, ambient env, cache or unenforced policy limits. Child
 * inherits non-CLOEXEC descriptors; caller must manage them. */
static inline int mulib_shebang_spawn(const mulib_shebang_launch_plan *p,pid_t *pid){
 if(!p||!pid||!mulib_shebang_runtime_valid(p->runtime)||!p->argv||!p->env||!p->argc||
    !p->argv[0]||strcmp(p->argv[0],p->runtime->path)||p->argv[p->argc]||p->env[p->envc])return MULIB_SBANG_INVALID;
 for(size_t i=0;i<p->argc;i++)if(!p->argv[i])return MULIB_SBANG_INVALID;
 for(size_t i=0;i<p->envc;i++)if(!p->env[i])return MULIB_SBANG_INVALID;
 if(p->mode!=MULIB_SBANG_INTERPRET||!(p->runtime->modes&1u)||p->cache||p->limits.required||
    p->limits.memory_bytes||p->limits.cpu_seconds||p->limits.wall_ms)return MULIB_SBANG_UNSUPPORTED;
 /* POSIX spawn only reads the pointer arrays/strings. */
 int rc=posix_spawn(pid,p->runtime->path,NULL,NULL,(char *const *)p->argv,(char *const *)p->env);
 if(rc){errno=rc;return MULIB_SBANG_IO;}
 return 0;
}
static inline int mulib_shebang_wait(pid_t pid,int *status){
 if(pid<=0||!status)return MULIB_SBANG_INVALID;
 int raw;pid_t got;do{got=waitpid(pid,&raw,0);}while(got<0&&errno==EINTR);
 if(got!=pid)return MULIB_SBANG_IO;
 *status=WIFEXITED(raw)?WEXITSTATUS(raw):WIFSIGNALED(raw)?128+WTERMSIG(raw):125;return 0;
}
#endif
#ifdef __cplusplus
}
#endif
#endif
