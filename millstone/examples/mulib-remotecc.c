/* Trusted local demonstration: independent client and worker stores exchanging
 * messages over a private socketpair. Not a network daemon or sandbox. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_SHA
#define MULIB_IMPL_CONTENTSTORE
#define MULIB_IMPL_ACTIONCACHE
#define MULIB_IMPL_TREESYNC
#define MULIB_IMPL_REMOTEEXEC
#define MULIB_IMPL_SANDBOX_PROFILE
#define MULIB_IMPL_IPC_FRAMED
#define MULIB_IMPL_SOCKET
#define MULIB_IMPL_PROCESS_STREAM
#define MULIB_IMPL_COMPILERCMD
#include "mulib-remoteexec.h"
#include "mulib-treesync.h"
#include "mulib-socket.h"
#include "mulib-process-stream.h"
#include "mulib-compilercmd.h"
#include <assert.h>
#include <stdio.h>
#include <sys/wait.h>

enum { CAP=65536 };
static const char *const compile_args[]={"cc","-c","hello.c","-o","hello.o",NULL};
static const char *const compile_env[]={"PATH=/usr/bin:/bin","LANG=C",NULL};
static const char *const output_names[]={"hello.o",NULL};
static const char source[]="int remote_answer(void) { return 42; }\n";
static void send_message(mulib_ipc_framed_t *s,mulib_remoteexec_kind kind,const void *data,size_t n){
    unsigned char frame[CAP];mulib_remoteexec_message m={kind,1,1,data,n};int64_t deadline;
    assert(!mulib_ipc_deadline(10000,&deadline));
    assert(!mulib_remoteexec_send(s,&m,frame,sizeof frame,deadline));
}
static mulib_remoteexec_message receive_message(mulib_ipc_framed_t *s,unsigned char frame[CAP],mulib_remoteexec_kind expected){
    mulib_remoteexec_message m;int64_t deadline;assert(!mulib_ipc_deadline(10000,&deadline));
    assert(!mulib_remoteexec_receive(s,&m,frame,CAP,deadline)&&m.kind==expected&&m.job==1&&m.fence==1);return m;
}
static void store_cleanup(mulib_contentstore *s){
    DIR *d=fdopendir(dup(s->dirfd));assert(d);struct dirent *e;
    while((e=readdir(d)))if(strcmp(e->d_name,".")&&strcmp(e->d_name,".."))assert(!unlinkat(s->dirfd,e->d_name,0));
    closedir(d);mulib_contentstore_close(s);
}
static int on_diagnostic(void *user,int stream,const unsigned char *data,size_t n){
    (void)user;return fwrite(data,1,n,stream==1?stdout:stderr)==n;
}
static void worker(mulib_socket_t *connection,const char *workspace,const char *cas){
    mulib_contentstore s=MULIB_CONTENTSTORE_INIT;assert(!mulib_contentstore_open(&s,cas,CAP));
    int root=open(workspace,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(root>=0);
    mulib_ipc_framed_t ipc;assert(!mulib_ipc_framed_init(&ipc,connection->fd,CAP));
    unsigned char frame[CAP],payload[CAP],digest[32],stored[32],tree[32];const unsigned char *bytes;size_t n,k;
    mulib_remoteexec_message m=receive_message(&ipc,frame,MULIB_REX_BLOB);
    assert(!mulib_remoteexec_blob_decode(m.payload,m.length,digest,&bytes,&n));
    assert(!mulib_contentstore_put(&s,bytes,n,stored)&&!memcmp(digest,stored,32));
    m=receive_message(&ipc,frame,MULIB_REX_TREE);
    mulib_treesync_manifest inputs=MULIB_TREESYNC_INIT,empty=MULIB_TREESYNC_INIT;
    assert(!mulib_treesync_decode(&inputs,m.payload,m.length,10,CAP));
    assert(!mulib_treesync_digest(&inputs,tree));
    assert(!mulib_treesync_apply(root,&s,&empty,&inputs));
    m=receive_message(&ipc,frame,MULIB_REX_SUBMIT);
    mulib_remoteexec_request request;assert(!mulib_remoteexec_request_decode(&request,m.payload,m.length));
    /* Fixed, locally trusted action: a real daemon must enforce a sandbox,
     * authenticated identity, complete toolchain and resource policy. */
    assert(!memcmp(tree,request.action.inputs,32)&&request.action.argc==5&&request.action.outputc==1&&request.action.envc==2);
    for(size_t i=0;i<5;++i)assert(!strcmp(request.action.argv[i],compile_args[i]));
    for(size_t i=0;i<2;++i)assert(!strcmp(request.action.env[i],compile_env[i]));
    assert(!strcmp(request.action.outputs[0],"hello.o")&&!strcmp(request.action.cwd,".")&&request.timeout_ms<=10000);
    mulib_compilercmd cmd;assert(!mulib_compilercmd_classify(request.action.argc,request.action.argv,&cmd)&&cmd.kind==MULIB_CC_COMPILE);
    mulib_ps_spec_t spec={.file="/usr/bin/cc",.argv=compile_args,.env=compile_env,.cwd=workspace,.timeout_ms=request.timeout_ms,.max_output_bytes=CAP};
    mulib_ps_t proc=MULIB_PS_INIT;assert(mulib_ps_start(&proc,&spec)==MULIB_PS_RUNNING);
    assert(mulib_ps_wait(&proc,on_diagnostic,NULL)==MULIB_PS_DONE&&proc.exit_code==0&&!proc.term_signal);
    mulib_ps_destroy(&proc);
    int fd=openat(root,"hello.o",O_RDONLY|O_CLOEXEC|O_NOFOLLOW);assert(fd>=0);
    unsigned char object[CAP/2];ssize_t count=read(fd,object,sizeof object);assert(count>0&&(size_t)count<sizeof object);close(fd);
    assert(!mulib_contentstore_put(&s,object,(size_t)count,stored));
    assert(!mulib_remoteexec_blob_encode(object,(size_t)count,payload,sizeof payload,&k));send_message(&ipc,MULIB_REX_BLOB,payload,k);
    mulib_remoteexec_result result={0,0,{0}};memcpy(result.artifact,stored,32);
    unsigned char result_bytes[40];assert(!mulib_remoteexec_result_encode(&result,result_bytes));send_message(&ipc,MULIB_REX_RESULT,result_bytes,40);
    mulib_remoteexec_request_free(&request);mulib_treesync_free(&inputs);assert(!unlinkat(root,"hello.c",0)&&!unlinkat(root,"hello.o",0));close(root);
    store_cleanup(&s);assert(!rmdir(cas));assert(!mulib_socket_close(connection));
}
int main(void){
    char root[]="/tmp/mulib-remotecc-demo-XXXXXX";assert(mkdtemp(root));char a[256],b[256],cas1[256],cas2[256],maps[256];
    snprintf(a,sizeof a,"%s/client",root);snprintf(b,sizeof b,"%s/worker",root);snprintf(cas1,sizeof cas1,"%s/cas1",root);snprintf(cas2,sizeof cas2,"%s/cas2",root);snprintf(maps,sizeof maps,"%s/cache",root);
    assert(!mkdir(a,0700)&&!mkdir(b,0700));int dir=open(a,O_RDONLY|O_DIRECTORY|O_CLOEXEC);assert(dir>=0);
    int fd=openat(dir,"hello.c",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);assert(fd>=0&&write(fd,source,sizeof source-1)==(ssize_t)(sizeof source-1));close(fd);
    mulib_contentstore s=MULIB_CONTENTSTORE_INIT;assert(!mulib_contentstore_open(&s,cas1,CAP));
    mulib_treesync_manifest tree=MULIB_TREESYNC_INIT;assert(!mulib_treesync_scan(dir,&s,10,CAP,&tree)&&tree.count==1);
    mulib_remoteexec_request request;memset(&request,0,sizeof request);request.action.cwd=".";request.action.argv=compile_args;request.action.argc=5;
    request.action.env=compile_env;request.action.envc=2;request.action.outputs=output_names;request.action.outputc=1;request.timeout_ms=10000;request.resources=(mulib_resource_amount){1,64u*1024u*1024u,CAP};
    /* Demo profile only, not a production toolchain fingerprint. */
    assert(mulib_sha256("trusted-demo-cc",15,request.action.toolchain));
    assert(!mulib_treesync_digest(&tree,request.action.inputs));unsigned char key[32];assert(!mulib_action_key(&request.action,key));
    mulib_socket_t client=MULIB_SOCKET_INIT,server=MULIB_SOCKET_INIT;assert(!mulib_socket_pair(&client,&server));
    pid_t pid=fork();assert(pid>=0);
    if(!pid){mulib_socket_close(&client);close(dir);mulib_contentstore_close(&s);worker(&server,b,cas2);_exit(0);}
    assert(!mulib_socket_close(&server));
    mulib_ipc_framed_t ipc;assert(!mulib_ipc_framed_init(&ipc,client.fd,CAP));
    unsigned char payload[CAP],frame[CAP],digest[32],stored[32];size_t n,k;void *bytes=NULL;
    assert(!mulib_contentstore_get(&s,tree.entries[0].digest,&bytes,&n));
    assert(!mulib_remoteexec_blob_encode(bytes,n,payload,sizeof payload,&k));free(bytes);send_message(&ipc,MULIB_REX_BLOB,payload,k);
    assert(!mulib_treesync_encode(&tree,payload,sizeof payload,&k));send_message(&ipc,MULIB_REX_TREE,payload,k);
    assert(!mulib_remoteexec_request_encode(&request,payload,sizeof payload,&k));send_message(&ipc,MULIB_REX_SUBMIT,payload,k);
    mulib_remoteexec_message m=receive_message(&ipc,frame,MULIB_REX_BLOB);const unsigned char *object;
    assert(!mulib_remoteexec_blob_decode(m.payload,m.length,digest,&object,&n)&&n>0);
    assert(!mulib_contentstore_put(&s,object,n,stored)&&!memcmp(digest,stored,32));
    m=receive_message(&ipc,frame,MULIB_REX_RESULT);mulib_remoteexec_result result;
    assert(!mulib_remoteexec_result_decode(&result,m.payload,m.length)&&!result.exit_code&&!result.signal_number&&!memcmp(result.artifact,stored,32));
    assert(!mulib_socket_close(&client));int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&!WEXITSTATUS(status));
    mulib_actioncache cache=MULIB_ACTIONCACHE_INIT;assert(!mulib_actioncache_open(&cache,maps,&s));assert(!mulib_actioncache_put(&cache,key,stored));
    assert(!mulib_actioncache_get(&cache,key,digest)&&!memcmp(digest,stored,32));
    printf("RemoteCC round trip: %zu bytes, cache hit verified\n",n);
    assert(!mulib_actioncache_remove(&cache,key));mulib_actioncache_close(&cache);mulib_treesync_free(&tree);store_cleanup(&s);
    assert(!unlinkat(dir,"hello.c",0));close(dir);assert(!rmdir(a)&&!rmdir(b)&&!rmdir(cas1)&&!rmdir(maps)&&!rmdir(root));
    return 0;
}
