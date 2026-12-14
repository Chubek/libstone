#if defined(__unix__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#define MULIB_IMPL_ARENA
#define MULIB_IMPL_JSON
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_PEG
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_YANTLR
#define MULIB_IMPL_YANTLR_STDLIB
#include "mulib-yantlr-stdlib.h"
#define MULIB_IMPL_YANTLR_MUNE
#include "mulib-yantlr-mune.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>
#if defined(__unix__)
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#endif

typedef enum { SHOW, EXTRACT, CHECK, LIST, INSPECT, SERVICES, BUILD } command;
static void usage(FILE *f) {
  fputs("usage: ly1 services.lua module.y1 [artifact]\n"
        "       ly1 inspect module.y1\n"
        "       ly1 services [services.lua|-]\n"
        "       ly1 check services.lua|- module.y1\n"
        "       ly1 list services.lua|- module.y1\n"
        "       ly1 extract services.lua|- module.y1 artifact\n"
        "       ly1 build services.lua|- module.y1 NEW_OUTPUT_DIR\n"
        "'-' selects the standard registry without a service file.\n"
        "check evaluates trusted services; inspect only parses.\n",f);
}
static void diagnostic(const mulib_yantlr_error_t *e) {
  fprintf(stderr,"%zu:%zu: %s\n",e->line,e->column,e->message);
}
static int inspect(const char *path) {
  mulib_yantlr_error_t e;
  mulib_yantlr_module_t *m=mulib_yantlr_load(path,NULL,&e);
  if(!m){diagnostic(&e);return 1;}
  printf("intermediary\t%s\n",mulib_yantlr_name(m));
  for(size_t i=0;i<mulib_yantlr_declaration_count(m);++i){
    mulib_yantlr_span_t span;const char *name=mulib_yantlr_declaration(m,i,&span);
    printf("declaration\t%s\t%zu\t%zu\n",name,span.offset,span.length);
  }
  for(size_t i=0;i<mulib_yantlr_dependency_count(m);++i){
    const mulib_yantlr_dependency_t *d=mulib_yantlr_dependency(m,i);
    printf("dependency\t%s\t%zu\t%zu\n",d->name,d->span.offset,d->span.length);
  }
  mulib_yantlr_module_destroy(m);return ferror(stdout)?1:0;
}
#if defined(__unix__)
/* The output directory must be new. Walk every path with directory fds and
 * O_NOFOLLOW; never overwrite. Evaluation happens before publication. */
static int publish_one(int root,const mulib_yantlr_artifact_t *a) {
  char path[4096],*part=path,*slash;int parent=dup(root),fd=-1,ok=0;
  if(parent<0||strlen(a->path)>=sizeof path)goto done;
  strcpy(path,a->path);
  while((slash=strchr(part,'/'))!=NULL){
    int child;*slash=0;
    if(mkdirat(parent,part,0700)&&errno!=EEXIST)goto done;
    child=openat(parent,part,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(child<0)goto done;
    close(parent);parent=child;part=slash+1;
  }
  fd=openat(parent,part,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
  if(fd<0)goto done;
  for(size_t pos=0;pos<a->length;){
    size_t chunk=a->length-pos;if(chunk>1048576u)chunk=1048576u;
    ssize_t n=write(fd,(const unsigned char *)a->data+pos,chunk);
    if(n<0&&errno==EINTR)continue;
    if(n<=0)goto done;
    pos+=(size_t)n;
  }
  ok=close(fd)==0;fd=-1;
done:
  if(fd>=0)close(fd);
  if(parent>=0)close(parent);
  return ok;
}
/* Best-effort cleanup after failed publication. Do not follow symlinks. */
static int clear_dir(int fd) {
  int copy=dup(fd),ok=1;DIR *dir;struct dirent *ent;
  if(copy<0)return 0;
  dir=fdopendir(copy);if(!dir){close(copy);return 0;}
  for(;;){
    errno=0;ent=readdir(dir);if(!ent){if(errno)ok=0;break;}
    if(!strcmp(ent->d_name,".")||!strcmp(ent->d_name,".."))continue;
    int child=openat(fd,ent->d_name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(child>=0){if(!clear_dir(child))ok=0;close(child);if(unlinkat(fd,ent->d_name,AT_REMOVEDIR))ok=0;}
    else if(unlinkat(fd,ent->d_name,0))ok=0;
  }
  if(closedir(dir))ok=0;
  return ok;
}
static int publish(const char *path,mulib_yantlr_run_t *run) {
  int root,ok=1;
  if(mkdir(path,0700)){perror(path);return 1;}
  root=open(path,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
  if(root<0){perror(path);rmdir(path);return 1;}
  for(size_t i=0;i<mulib_yantlr_artifact_count(run);++i){
    const mulib_yantlr_artifact_t *a=mulib_yantlr_artifact(run,i);
    if(!publish_one(root,a)){fprintf(stderr,"publication failed: %s\n",a->path);ok=0;break;}
  }
  if(!ok&&!clear_dir(root))fputs("warning: output cleanup incomplete\n",stderr);
  close(root);
  if(!ok&&rmdir(path))fputs("warning: could not remove output directory\n",stderr);
  return ok?0:1;
}
#else
static int publish(const char *path,mulib_yantlr_run_t *run) {
  (void)path;(void)run;fputs("build publication requires POSIX directory APIs\n",stderr);return 1;
}
#endif
static int execute(command cmd,const char *script,const char *path,const char *extra) {
  mulib_mune_state_t *state=NULL;mulib_mune_result_t *result=NULL;mulib_mune_error_t me={0};
  mulib_ly1_t *bridge=NULL;mulib_yantlr_stdlib_t *lib=NULL;mulib_yantlr_module_t *m=NULL;
  mulib_yantlr_run_t *run=NULL;mulib_yantlr_error_t e;
  const mulib_yantlr_binding_t *b;size_t n;int rc=1,found=0;
  state=mulib_mune_state_create(NULL);if(!state)goto done;
  if(script&&strcmp(script,"-")&&mulib_mune_run_file(state,script,&result,&me)){
    fprintf(stderr,"%s\n",me.message?me.message:"cannot load Lua services");goto done;
  }
  lib=mulib_yantlr_stdlib_create(NULL);if(!lib)goto done;
  b=mulib_yantlr_stdlib_bindings(lib,&n);
  bridge=mulib_ly1_create(state,b,n);if(!bridge){fputs("invalid or duplicate ly1 service\n",stderr);goto done;}
  b=mulib_ly1_bindings(bridge,&n);
  if(cmd==SERVICES){for(size_t i=0;i<n;++i)printf("%s\t%zu\t%s\n",b[i].name,b[i].arity,b[i].constant?"constant":"function");rc=ferror(stdout)?1:0;goto done;}
  m=mulib_yantlr_load(path,NULL,&e);if(!m){diagnostic(&e);goto done;}
  run=mulib_yantlr_evaluate(m,b,n,NULL,&e);if(!run){diagnostic(&e);goto done;}
  if(cmd==CHECK){rc=0;goto done;}
  if(cmd==BUILD){rc=publish(extra,run);goto done;}
  for(size_t i=0;i<mulib_yantlr_artifact_count(run);++i){
    const mulib_yantlr_artifact_t *a=mulib_yantlr_artifact(run,i);
    if(cmd==EXTRACT&&strcmp(extra,a->path))continue;
    found=1;
    if(cmd==LIST){printf("%s\t%zu\n",a->path,a->length);continue;}
    if(cmd==SHOW)printf("%s (%zu bytes)\n",a->path,a->length);
    if(a->length&&fwrite(a->data,1,a->length,stdout)!=a->length)goto done;
    if(cmd==SHOW)putchar('\n');
  }
  if(cmd==EXTRACT&&!found){fprintf(stderr,"artifact not found: %s\n",extra);goto done;}
  rc=fflush(stdout)||ferror(stdout)?1:0;
done:
  mulib_yantlr_run_destroy(run);mulib_yantlr_module_destroy(m);
  mulib_ly1_destroy(bridge);mulib_yantlr_stdlib_destroy(lib);
  mulib_mune_result_destroy(result);if(state)mulib_mune_state_destroy(state);
  return rc;
}
int main(int argc,char **argv) {
  if(argc==2&&(!strcmp(argv[1],"--help")||!strcmp(argv[1],"-h"))){usage(stdout);return 0;}
  if(argc>1){
    const char *cmd=argv[1];
    if(!strcmp(cmd,"inspect")){if(argc==3)return inspect(argv[2]);goto bad;}
    if(!strcmp(cmd,"services")){if(argc==2||argc==3)return execute(SERVICES,argc==3?argv[2]:"-",NULL,NULL);goto bad;}
    if(!strcmp(cmd,"check")||!strcmp(cmd,"list")){if(argc==4)return execute(!strcmp(cmd,"check")?CHECK:LIST,argv[2],argv[3],NULL);goto bad;}
    if(!strcmp(cmd,"extract")||!strcmp(cmd,"build")){if(argc==5)return execute(!strcmp(cmd,"build")?BUILD:EXTRACT,argv[2],argv[3],argv[4]);goto bad;}
    if(argc==3||argc==4)return execute(argc==4?EXTRACT:SHOW,argv[1],argv[2],argc==4?argv[3]:NULL);
  }
bad:usage(stderr);return 2;
}
