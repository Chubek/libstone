/* Example binfmt_misc loader for trusted shell-comment-compatible source.
 * Register with flags P disabled, no C. This demonstration is deliberately
 * not a sandbox and refuses privileged execution. */
#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_SEMVER
#define MULIB_SHEBANG_SOURCE_POSIX
#define MULIB_SHEBANG_LAUNCH_POSIX
#include "mulib-shebang-source.h"
#include "mulib-shebang-launch.h"
#include <fcntl.h>
#include <unistd.h>
static int options(void *ctx,const char *const *args,size_t count){
 (void)ctx;return count==1&&!strcmp(args[0],"-e");
}
int main(int argc,char **argv){
 if(argc<2){fprintf(stderr,"usage: %s SCRIPT [ARG ...]\n",argv[0]);return 0;}
 if(getuid()==0||geteuid()!=getuid()||getegid()!=getgid())return 126;
 int fd=open(argv[1],O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
 if(fd<0)return 126;
 /* Pass the already-open script identity, not the mutable pathname. Linux
  * /proc must be mounted. Descriptor deliberately survives exec. */
 if(fd<3){int replacement=fcntl(fd,F_DUPFD,3);close(fd);fd=replacement;if(fd<0)return 126;}
 char path[64];int z=snprintf(path,sizeof path,"/proc/self/fd/%d",fd);
 if(z<0||(size_t)z>=sizeof path){close(fd);return 126;}
 char *data=(char *)malloc(1024*1024);if(!data){close(fd);return 126;}
 size_t size;mulib_shebang_header header;int result=126;
 if(mulib_shebang_read_fd(fd,data,1024*1024,&size)||mulib_shebang_parse_header(data,size,&header))goto done;
 /* This is an explicit host-controlled registry, not a script-selected path. */
 mulib_shebang_runtime runtime={"sh","1.0.0","/bin/sh",NULL,0,1,NULL};
 mulib_shebang_policy policy;memset(&policy,0,sizeof policy);policy.modes=1;policy.allow_network=1;policy.allow_args=options;
 mulib_shebang_invocation inv={path,NULL,(const char *const *)argv+2,(size_t)argc-2};
 const char *base[]={"PATH=/usr/bin:/bin","LANG=C"};
 const char *args[128],*env[64];char abuf[8192],ebuf[8192];mulib_shebang_launch_plan plan;
 if(mulib_shebang_prepare(&header,&runtime,1,&policy,&inv,base,2,NULL,0,
    abuf,sizeof abuf,args,128,ebuf,sizeof ebuf,env,64,&plan))goto done;
 pid_t pid;if(!mulib_shebang_spawn(&plan,&pid)){if(mulib_shebang_wait(pid,&result))result=126;}
done:
 free(data);close(fd);return result;
}
