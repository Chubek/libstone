#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_SEMVER
#define MULIB_IMPL_SHA
#define MULIB_SHEBANG_SOURCE_POSIX
#define MULIB_SHEBANG_BINFMT_LINUX
#define MULIB_SHEBANG_LAUNCH_POSIX
#include "mulib-shebang-probe.h"
#include "mulib-shebang-line.h"
#include "mulib-shebang-binfmt.h"
#include "mulib-shebang-source.h"
#include "mulib-shebang-cachekey.h"
#include "mulib-shebang-launch.h"
#include <assert.h>
#include <fcntl.h>
#include <unistd.h>
static void probe_test(void){
 unsigned char magic[]={ '#','%',0 },mask[]={255,255,0},p[]={'#','%','X'};
 mulib_shebang_rule rules[]={{magic,mask,0,3,1,7},{magic,NULL,0,2,2,8}};
 size_t id=0;assert(mulib_shebang_dispatch(p,sizeof p,rules,2,&id)==0&&id==8);
 rules[1]=rules[0];assert(mulib_shebang_dispatch(p,sizeof p,rules,2,&id)==MULIB_SBANG_AMBIGUOUS);
 assert(!mulib_shebang_match(p,1,rules));
}
static void split_test(void){
 const char src[]="a 'x y' \"z\\\"q\" '' $HOME \\*";
 mulib_shebang_span s={src,sizeof(src)-1};char buf[64];const char *v[10];size_t n;
 assert(!mulib_shebang_split(s,buf,sizeof buf,v,10,&n)&&n==6);
 assert(!strcmp(v[1],"x y")&&!strcmp(v[2],"z\"q")&&!strcmp(v[3],"")&&!strcmp(v[4],"$HOME")&&!strcmp(v[5],"*"));
 mulib_shebang_span bad={"'\"x",3};assert(mulib_shebang_split(bad,buf,sizeof buf,v,10,&n)==MULIB_SBANG_INVALID);
 assert(mulib_shebang_split(s,buf,1,v,10,&n)==MULIB_SBANG_LIMIT);
}
static const char script[]="#%EXEC 1\r\n# runtime: sh\n# version: >=1.0.0,<2.0.0\n# args: -e\n# env.LANG: C\n# mode: interpret\n#%END\nexit 7\n";
static int approved(void *ctx,const char *const *a,size_t n){(void)ctx;return n==1&&!strcmp(a[0],"-e");}
static void header_test(void){
 const char single[]="#! /usr/bin/env python3 -u  \nprint()";
 mulib_shebang_line line;
 assert(!mulib_shebang_parse_line(single,sizeof single-1,"#!",256,1,&line)&&
    mulib_sbang_eq(line.interpreter,"/usr/bin/env")&&mulib_sbang_eq(line.argument,"python3 -u"));
 const char alt[]="@!lua -v\nbody";
 assert(!mulib_shebang_parse_line(alt,sizeof alt-1,"@!",256,0,&line)&&mulib_sbang_eq(line.interpreter,"lua"));

 mulib_shebang_header h;mulib_shebang_span body;
 assert(!mulib_shebang_parse_header(script,sizeof script-1,&h)&&!mulib_shebang_body(script,sizeof script-1,&h,&body)&&mulib_sbang_eq(body,"exit 7\n"));
 const char dup[]="#%EXEC 1\n# runtime: a\n# runtime: b\n#%END\n";
 assert(mulib_shebang_parse_header(dup,sizeof dup-1,&h)==MULIB_SBANG_INVALID);
 const char unknown[]="#%EXEC 1\n# runtime: a\n# unexpected: b\n#%END\n";
 assert(mulib_shebang_parse_header(unknown,sizeof unknown-1,&h)==MULIB_SBANG_INVALID);
 const char truncated[]="#%EXEC 1\n# runtime: a\n";
 assert(mulib_shebang_parse_header(truncated,sizeof truncated-1,&h)==MULIB_SBANG_INVALID);
 const char custom[]="//RUN\n//runtime: lua\n//STOP\nbody";
 mulib_shebang_syntax sy={"//RUN","//STOP","//"};
 assert(!mulib_shebang_parse_custom(custom,sizeof custom-1,&sy,&h)&&mulib_sbang_eq(h.runtime,"lua"));
}
static void binfmt_test(void){
 unsigned char magic[]={0,'#',':'},mask[]={255,15,255};
 mulib_shebang_binfmt b={"custom","/usr/local/bin/loader",NULL,{magic,mask,0,3,1,0},MULIB_SBANG_BINFMT_P|MULIB_SBANG_BINFMT_O};
 char text[512];size_t n;
 assert(!mulib_shebang_binfmt_encode(&b,text,sizeof text,&n));
 assert(!strcmp(text,":custom:M:0:\\x00\\x23\\x3a:\\xff\\x0f\\xff:/usr/local/bin/loader:PO")&&n==strlen(text));
 b.name="register";assert(mulib_shebang_binfmt_encode(&b,text,sizeof text,&n)==MULIB_SBANG_INVALID);
 b.name="custom";b.flags=8;assert(mulib_shebang_binfmt_encode(&b,text,sizeof text,&n)==MULIB_SBANG_INVALID);
 b.flags=0;b.rule.offset=127;assert(mulib_shebang_binfmt_encode(&b,text,sizeof text,&n)==MULIB_SBANG_INVALID);
 mulib_shebang_binfmt ext={"custom","/usr/local/bin/loader","execstone",{0},0};
 assert(!mulib_shebang_binfmt_encode(&ext,text,sizeof text,&n)&&!strcmp(text,":custom:E::execstone::/usr/local/bin/loader:"));
#if defined(__linux__)
 int dir=open("/tmp",O_RDONLY|O_DIRECTORY);assert(dir>=0);
 assert(mulib_shebang_binfmt_register_at(dir,&ext)==MULIB_SBANG_IO);close(dir);
#endif
}
static void registry_test(void){
 mulib_shebang_header h;assert(!mulib_shebang_parse_header(script,sizeof script-1,&h));
 mulib_shebang_runtime r[]={{"sh","1.0.0","/bin/sh",NULL,0,1,NULL},{"sh","1.5.0","/bin/sh",NULL,0,1,NULL},{"sh","2.0.0","/bin/sh",NULL,0,1,NULL}};
 size_t chosen;assert(!mulib_shebang_resolve(&h,r,3,&chosen)&&chosen==1);
 r[0].version="1.5.0+build";assert(mulib_shebang_resolve(&h,r,3,&chosen)==MULIB_SBANG_AMBIGUOUS);
 mulib_shebang_span q={">=1.0.0,bad",12};
 assert(mulib_shebang_constraint(q,"0.1.0")==MULIB_SBANG_INVALID);
}
static void cache_test(void){
 unsigned char backend[32]={0},x[32],y[32];const char *a[]={"ab","c"},*b[]={"a","bc"};
 assert(!mulib_shebang_cachekey(script,sizeof script-1,backend,"x86_64",NULL,0,a,2,NULL,0,x));
 assert(!mulib_shebang_cachekey(script,sizeof script-1,backend,"x86_64",NULL,0,b,2,NULL,0,y)&&memcmp(x,y,32));
}
static void launch_test(void){
 char pathname[]="/tmp/mulib-sbang-XXXXXX";int fd=mkstemp(pathname);assert(fd>=0);
 assert(write(fd,script,sizeof script-1)==(ssize_t)(sizeof script-1));
 char data[1024];size_t n;assert(mulib_shebang_read_fd(fd,data,4,&n)==MULIB_SBANG_LIMIT);
 assert(!mulib_shebang_read_fd(fd,data,sizeof data,&n)&&n==sizeof script-1&&!close(fd));
 mulib_shebang_header h;assert(!mulib_shebang_parse_header(data,n,&h));
 const char *input[]={"/loader",pathname,"original name","argument"};mulib_shebang_invocation inv;
 assert(!mulib_shebang_invocation_parse(input,4,1,&inv)&&inv.count==1&&!strcmp(inv.original_argv0,"original name"));
 mulib_shebang_runtime runtime={"sh","1.2.0","/bin/sh",NULL,0,1,NULL};
 mulib_shebang_policy policy={0};policy.modes=1;policy.allow_network=1;policy.allow_args=approved;
 const char *base[]={"LANG=en_US","HOME=/tmp"},*allow[]={"LANG"};
 char args[128],envbuf[256];const char *argv[16],*env[16];mulib_shebang_launch_plan plan;
 assert(!mulib_shebang_prepare(&h,&runtime,1,&policy,&inv,base,2,allow,1,args,sizeof args,argv,16,envbuf,sizeof envbuf,env,16,&plan));
 assert(plan.argc==4&&!strcmp(argv[1],"-e")&&!strcmp(argv[2],pathname)&&!strcmp(argv[3],"argument")&&!strcmp(env[0],"LANG=C")&&!strcmp(env[1],"HOME=/tmp"));
 pid_t pid;int status;assert(!mulib_shebang_spawn(&plan,&pid)&&!mulib_shebang_wait(pid,&status)&&status==7);
 policy.allow_args=NULL;assert(mulib_shebang_make_argv(&runtime,&h,&policy,&inv,args,sizeof args,argv,16,&n)==MULIB_SBANG_DENIED);
 policy.max_memory_bytes=4096;mulib_shebang_limits limits;
 assert(mulib_shebang_check_policy(&h,&policy,&limits)==MULIB_SBANG_UNSUPPORTED);
 policy.backend_enforcement=MULIB_SBANG_ENFORCE_MEMORY;assert(!mulib_shebang_check_policy(&h,&policy,&limits)&&limits.memory_bytes==4096);
 plan.limits=limits;assert(mulib_shebang_spawn(&plan,&pid)==MULIB_SBANG_UNSUPPORTED);
 assert(mulib_shebang_make_env(&h,base,2,NULL,0,envbuf,sizeof envbuf,env,16,&n)==MULIB_SBANG_DENIED);
 assert(!unlink(pathname));
}
/* Random byte/length inputs exercise bounded parsers without relying on NUL
 * termination. Seed is fixed so sanitizer failures are reproducible. */
static void malformed_inputs(void){
 uint32_t seed=1234567;char bytes[300],scratch[300];const char *v[33];size_t argc;
 for(unsigned trial=0;trial<4000;trial++){
  seed=seed*1664525u+1013904223u;size_t n=seed%sizeof bytes;
  for(size_t i=0;i<n;i++){seed=seed*1664525u+1013904223u;bytes[i]=(char)(seed>>24);}
  if(n>=9&&trial%3==0)memcpy(bytes,"#%EXEC 1\n",9);
  mulib_shebang_header h;mulib_shebang_line l;mulib_shebang_span span={bytes,n};
  (void)mulib_shebang_parse_header(bytes,n,&h);
  (void)mulib_shebang_parse_line(bytes,n,"#!",256,1,&l);
  (void)mulib_shebang_split(span,scratch,sizeof scratch,v,33,&argc);
 }
}
int main(void){malformed_inputs();probe_test();split_test();header_test();binfmt_test();registry_test();cache_test();launch_test();return 0;}
