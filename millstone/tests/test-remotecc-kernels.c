#define _POSIX_C_SOURCE 200809L
#define MULIB_IMPL_SHA
#define MULIB_IMPL_CRYPTOHASH
#define MULIB_IMPL_SANDBOX_PROFILE
#define MULIB_IMPL_IPC_FRAMED
#define MULIB_IMPL_RESOURCEBUDGET
#define MULIB_IMPL_JOBLEASE
#define MULIB_IMPL_WORKSTEAL
#define MULIB_IMPL_WORKERPOOL
#define MULIB_IMPL_NET_BACKOFF
#define MULIB_IMPL_NET_HEARTBEAT
#define MULIB_IMPL_NET_RTT
#define MULIB_IMPL_NET_REPLAY_WINDOW
#define MULIB_IMPL_NET_CIDR
#define MULIB_IMPL_NET_UDP
#define MULIB_IMPL_CONTENTSTORE
#define MULIB_IMPL_TOOLCHAINFINGERPRINT
#define MULIB_IMPL_ACTIONCACHE
#define MULIB_IMPL_TREESYNC
#define MULIB_IMPL_COMPILERCMD
#define MULIB_IMPL_LAN_DISCOVERY
#define MULIB_IMPL_REMOTEEXEC
#define MULIB_IMPL_REMOTEBUILD
#include "mulib-remoteexec.h"
#include "mulib-remotebuild.h"
#include "mulib-treesync.h"
#include "mulib-toolchainfingerprint.h"
#include "mulib-compilercmd.h"
#include "mulib-lan-discovery.h"
#include "mulib-worksteal.h"
#include "mulib-net-backoff.h"
#include "mulib-net-heartbeat.h"
#include "mulib-net-rtt.h"
#include "mulib-net-replay-window.h"
#include "mulib-net-cidr.h"
#include <assert.h>
#include <stdio.h>
#include <sys/wait.h>

static void budgets_and_leases(void) {
    mulib_resourcebudget b;
    mulib_resource_amount limit={2,100,200}, a={1,70,100};
    assert(!mulib_resourcebudget_init(&b,limit));
    assert(!mulib_resourcebudget_take(&b,a));
    assert(mulib_resourcebudget_take(&b,a)==-EAGAIN);
    assert(!mulib_resourcebudget_release(&b,a));
    assert(mulib_resourcebudget_release(&b,a)==-EINVAL);
    mulib_joblease l;
    uint64_t f,g;
    assert(!mulib_joblease_init(&l,1,2));
    assert(!mulib_joblease_acquire(&l,2,10,5,&f));
    assert(mulib_joblease_renew(&l,2,f,11,1)==-EINVAL);
    assert(!mulib_joblease_renew(&l,2,f,11,6));
    assert(mulib_joblease_expire(&l,17)==1);
    assert(!mulib_joblease_acquire(&l,3,17,5,&g)&&g!=f);
    assert(mulib_joblease_finish(&l,2,f,18,1,0)==-ESTALE);
    assert(!mulib_joblease_finish(&l,3,g,18,1,0));
    assert(l.state==MULIB_LEASE_DONE);
}
typedef struct {mulib_worksteal *q;size_t worker; unsigned *counts;pthread_mutex_t *mutex;} steal_arg;
static void *steal_thread(void *ptr){
    steal_arg *a=ptr;uint64_t job;size_t from;
    while(!mulib_worksteal_take(a->q,a->worker,&job,&from)){
        assert(job>=1&&job<=256&&from<4);
        pthread_mutex_lock(a->mutex);++a->counts[job-1];pthread_mutex_unlock(a->mutex);
    }return NULL;
}
static void worksteal(void) {
    mulib_worksteal q;assert(!mulib_worksteal_init(&q,4,256));
    for(unsigned i=1;i<=256;++i)assert(!mulib_worksteal_push(&q,0,i));
    assert(mulib_worksteal_push(&q,0,257)==-ENOSPC);
    unsigned counts[256]={0};pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;pthread_t threads[4];steal_arg args[4];
    for(size_t i=0;i<4;++i){args[i]=(steal_arg){&q,i,counts,&mu};assert(!pthread_create(threads+i,NULL,steal_thread,args+i));}
    for(size_t i=0;i<4;++i)assert(!pthread_join(threads[i],NULL));
    for(size_t i=0;i<256;++i)assert(counts[i]==1);
    pthread_mutex_destroy(&mu);mulib_worksteal_destroy(&q);
}
static void scheduler(void){
    unsigned char tc[32]={1},action[32]={2},result[32]={3},other[32]={4};
    mulib_workerpool p;mulib_resource_amount limit={2,100,200},a={1,40,50};uint64_t epoch;
    assert(!mulib_workerpool_init(&p,2,4));
    assert(!mulib_workerpool_register(&p,1,tc,limit,0,&epoch));
    mulib_worker_reservation rr;assert(mulib_workerpool_reserve(&p,other,a,&rr)==-EAGAIN);
    assert(!mulib_workerpool_reserve(&p,tc,a,&rr)&&mulib_workerpool_valid(&p,&rr));
    assert(!mulib_workerpool_release(&p,rr.token));assert(mulib_workerpool_release(&p,rr.token)==-ESTALE);
    mulib_remotebuild b;assert(!mulib_remotebuild_init(&b,&p,3,3));
    for(uint64_t j=1;j<=3;++j)assert(!mulib_remotebuild_add(&b,j,tc,action,a,2));
    assert(!mulib_remotebuild_dependency(&b,2,1));assert(!mulib_remotebuild_dependency(&b,3,2));assert(!mulib_remotebuild_seal(&b));
    mulib_remotebuild_dispatch d,e;assert(!mulib_remotebuild_next(&b,1,5,&d)&&d.job==1);
    assert(mulib_remotebuild_next(&b,1,5,&e)==-EAGAIN);
    assert(!mulib_remotebuild_next(&b,6,5,&e)&&e.job==1&&e.fence!=d.fence);
    assert(mulib_remotebuild_finish(&b,&d,7,1,0,result)==-ESTALE);
    assert(!mulib_remotebuild_finish(&b,&e,7,1,0,result));
    assert(!mulib_remotebuild_next(&b,7,5,&e)&&e.job==2);
    assert(!mulib_remotebuild_finish(&b,&e,8,0,0,NULL));
    size_t done,failed,running;assert(!mulib_remotebuild_status(&b,&done,&failed,&running)&&done==1&&failed==2&&!running);
    mulib_remotebuild_destroy(&b);
    assert(!mulib_remotebuild_init(&b,&p,2,2));
    assert(!mulib_remotebuild_add(&b,4,tc,action,a,1));assert(!mulib_remotebuild_add(&b,5,tc,action,a,1));
    assert(!mulib_remotebuild_dependency(&b,4,5));assert(!mulib_remotebuild_dependency(&b,5,4));assert(mulib_remotebuild_seal(&b)==-ELOOP);mulib_remotebuild_destroy(&b);
    assert(!mulib_remotebuild_init(&b,&p,1,0));assert(!mulib_remotebuild_add(&b,6,tc,action,a,2));assert(!mulib_remotebuild_seal(&b));
    assert(!mulib_remotebuild_next(&b,8,50,&d));assert(!mulib_remotebuild_tick(&b,10,10));
    assert(mulib_remotebuild_finish(&b,&d,10,1,0,result)==-ESTALE);
    assert(!mulib_workerpool_register(&p,1,tc,limit,11,&epoch));
    assert(!mulib_remotebuild_next(&b,11,50,&e)&&d.epoch!=e.epoch);
    assert(!mulib_remotebuild_finish(&b,&e,12,1,0,result));
    mulib_remotebuild_destroy(&b);mulib_workerpool_destroy(&p);
}
static void networking(void){
    mulib_net_cidr a,b;char formatted[80];
    assert(!mulib_net_cidr_parse(&a,"192.168.10.244/24"));
    assert(!mulib_net_cidr_format(&a,formatted,sizeof formatted)&&!strcmp(formatted,"192.168.10.0/24"));
    assert(mulib_net_cidr_contains(&a,"192.168.10.9")&&!mulib_net_cidr_contains(&a,"192.168.11.9"));
    assert(!mulib_net_cidr_parse(&b,"192.168.10.128/25")&&mulib_net_cidr_covers(&a,&b));
    assert(!mulib_net_cidr_parse(&a,"2001:db8::ffff/64")&&mulib_net_cidr_contains(&a,"2001:db8::123"));
    assert(mulib_net_cidr_parse(&a,"::/129")==-EINVAL);assert(!mulib_net_cidr_parse(&a,"::/0")&&mulib_net_cidr_contains(&a,"ff02::1"));
    mulib_net_backoff bo;uint64_t delay;
    assert(!mulib_net_backoff_init(&bo,4,16,3));assert(!mulib_net_backoff_next(&bo,0,&delay)&&delay==2);
    assert(!mulib_net_backoff_next(&bo,0,&delay)&&delay==4);assert(!mulib_net_backoff_next(&bo,0,&delay)&&delay==8);
    assert(mulib_net_backoff_next(&bo,0,&delay)==-ETIMEDOUT);mulib_net_backoff_reset(&bo);
    assert(!mulib_net_backoff_next(&bo,3,&delay)&&delay==2);
    mulib_net_heartbeat hb;assert(!mulib_net_heartbeat_init(&hb,10,5,15));assert(mulib_net_heartbeat_poll(&hb,15)==1);
    assert(!mulib_net_heartbeat_sent(&hb,15));assert(mulib_net_heartbeat_poll(&hb,14)==-EINVAL);
    assert(mulib_net_heartbeat_poll(&hb,25)==2);
    mulib_net_rtt r;assert(!mulib_net_rtt_init(&r,10,1000,100));assert(!mulib_net_rtt_sample(&r,100)&&r.rto==300);
    assert(!mulib_net_rtt_timeout(&r)&&r.rto==600);assert(!mulib_net_rtt_sample(&r,100)&&r.rto==250);
    mulib_net_replay_window win;mulib_net_replay_init(&win);
    assert(mulib_net_replay_accept(&win,100)&&!mulib_net_replay_accept(&win,100));
    assert(mulib_net_replay_accept(&win,164)&&!mulib_net_replay_accept(&win,100));
    assert(mulib_net_replay_accept(&win,163));assert(mulib_net_replay_accept(&win,229)&&!mulib_net_replay_accept(&win,100));
    unsigned char key[32]={7},wire[MULIB_LAN_DISCOVERY_SIZE];
    mulib_lan_discovery msg={MULIB_LAN_OFFER,123,42,8,3000,7890,{1}},decoded;
    assert(!mulib_lan_discovery_encode(&msg,key,wire));assert(!mulib_lan_discovery_decode(&decoded,key,wire,sizeof wire,123)&&decoded.worker==42);
    assert(mulib_lan_discovery_decode(&decoded,key,wire,sizeof wire,124)==-EPROTO);
    wire[7]^=1;assert(mulib_lan_discovery_decode(&decoded,key,wire,sizeof wire,123)==-EACCES);
    mulib_net_udp x=MULIB_NET_UDP_INIT,y=MULIB_NET_UDP_INIT;mulib_net_udp_address bind,addr,src;
    assert(!mulib_net_udp_address_parse(&bind,"127.0.0.1",0));
    assert(!mulib_net_udp_open(&x,&bind,0));assert(!mulib_net_udp_open(&y,&bind,0));
    assert(!mulib_net_udp_local(&y,&addr));assert(!mulib_lan_discovery_send(&x,&addr,&msg,key));
    struct pollfd fd={y.fd,POLLIN,0};assert(poll(&fd,1,1000)==1);
    assert(!mulib_lan_discovery_receive(&y,&src,&decoded,key,123)&&decoded.worker==42);
    assert(!mulib_net_udp_send(&x,&addr,"hello",5));assert(poll(&fd,1,1000)==1);
    size_t n;char small[2];assert(mulib_net_udp_receive(&y,&src,small,sizeof small,&n)==-EMSGSIZE);
    mulib_net_udp_close(&x);mulib_net_udp_close(&y);
}
static void wire(void){
    const char *args[]={"cc","-c","file.c","-o","file.o"},*env[]={"LANG=C"},*outputs[]={"file.o"};
    mulib_remoteexec_request req;memset(&req,0,sizeof req);req.action.cwd=".";req.action.argv=args;req.action.argc=5;req.action.env=env;req.action.envc=1;req.action.outputs=outputs;req.action.outputc=1;
    req.timeout_ms=1000;req.resources=(mulib_resource_amount){1,1024,1024};req.action.toolchain[0]=1;req.action.inputs[0]=2;
    unsigned char key[32],decodedkey[32],payload[4096],msg[8192],recvbuf[8192];size_t n,k;
    assert(!mulib_action_key(&req.action,key));
    const char *duplicate[]={"LANG=C","LANG=POSIX"};req.action.env=duplicate;req.action.envc=2;
    assert(mulib_action_key(&req.action,key)==-EINVAL);req.action.env=env;req.action.envc=1;
    assert(!mulib_remoteexec_request_encode(&req,payload,sizeof payload,&n));
    mulib_remoteexec_request decoded;assert(!mulib_remoteexec_request_decode(&decoded,payload,n));assert(!mulib_action_key(&decoded.action,decodedkey)&&!memcmp(key,decodedkey,32));mulib_remoteexec_request_free(&decoded);
    for(size_t cut=0;cut<n;++cut)assert(mulib_remoteexec_request_decode(&decoded,payload,cut)<0);
    mulib_remoteexec_message m={MULIB_REX_SUBMIT,1,2,payload,n},out;assert(!mulib_remoteexec_encode(&m,msg,sizeof msg,&k));assert(!mulib_remoteexec_decode(&out,msg,k)&&out.job==1&&out.fence==2&&out.length==n);
    msg[4]=2;assert(mulib_remoteexec_decode(&out,msg,k)==-EPROTO);
    unsigned char blob[64],digest[32];const unsigned char *blob_bytes;size_t blob_n;
    assert(!mulib_remoteexec_blob_encode("xyz",3,blob,sizeof blob,&blob_n));
    assert(!mulib_remoteexec_blob_decode(blob,blob_n,digest,&blob_bytes,&k)&&k==3&&!memcmp(blob_bytes,"xyz",3));
    blob[32]^=1;assert(mulib_remoteexec_blob_decode(blob,blob_n,digest,&blob_bytes,&k)==-EBADMSG);

    int fds[2];assert(!socketpair(AF_UNIX,SOCK_STREAM,0,fds));
    mulib_ipc_framed_t x,y;assert(!mulib_ipc_framed_init(&x,fds[0],8192));assert(!mulib_ipc_framed_init(&y,fds[1],8192));
    int64_t end;assert(!mulib_ipc_deadline(1000,&end));assert(!mulib_remoteexec_send(&x,&m,msg,sizeof msg,end));
    assert(!mulib_remoteexec_receive(&y,&out,recvbuf,sizeof recvbuf,end)&&out.job==1&&!memcmp(out.payload,payload,n));
    close(fds[0]);close(fds[1]);
    mulib_remoteexec_result rr={0,0,{3}},decodedr;unsigned char result[40];assert(!mulib_remoteexec_result_encode(&rr,result));assert(!mulib_remoteexec_result_decode(&decodedr,result,40)&&!memcmp(rr.artifact,decodedr.artifact,32));
    mulib_compilercmd cc;assert(!mulib_compilercmd_classify(5,args,&cc)&&cc.kind==MULIB_CC_COMPILE);
    const char *bad[]={"cc","-c","x.c","-o","x.o","-fplugin=foo.so"};assert(!mulib_compilercmd_classify(6,bad,&cc)&&cc.kind==MULIB_CC_LOCAL);
}
static int diff_callback(void *user,const mulib_treesync_entry *a,const mulib_treesync_entry *b){unsigned *n=user;assert(a||b);++*n;return 0;}
static void storage(void){
    char root[]="/tmp/mulib-remotecc-XXXXXX";assert(mkdtemp(root));char blob[256],map[256],src[256],dst[256];
    snprintf(blob,sizeof blob,"%s/blobs",root);snprintf(map,sizeof map,"%s/maps",root);snprintf(src,sizeof src,"%s/src",root);snprintf(dst,sizeof dst,"%s/dst",root);
    mulib_contentstore s=MULIB_CONTENTSTORE_INIT;assert(!mulib_contentstore_open(&s,blob,1u<<20));
    unsigned char digest[32],hash[32],action[32]={1},key1[32],key2[32];assert(!mulib_contentstore_put(&s,"hello",5,digest));assert(!mulib_contentstore_put(&s,"hello",5,hash)&&!memcmp(digest,hash,32));
    void *bytes=NULL;size_t n=0;assert(!mulib_contentstore_get(&s,digest,&bytes,&n)&&n==5&&!memcmp(bytes,"hello",5));free(bytes);
    mulib_actioncache cache=MULIB_ACTIONCACHE_INIT;assert(!mulib_actioncache_open(&cache,map,&s));
    assert(!mulib_actioncache_put(&cache,action,digest));assert(!mulib_actioncache_get(&cache,action,hash)&&!memcmp(hash,digest,32));
    assert(!mulib_contentstore_put(&s,"world",5,hash));assert(mulib_actioncache_put(&cache,action,hash)==-EEXIST);
    assert(!mkdir(src,0700)&&!mkdir(dst,0700));int a=open(src,O_RDONLY|O_DIRECTORY),b=open(dst,O_RDONLY|O_DIRECTORY);assert(a>=0&&b>=0);
    assert(!mkdirat(a,"sub",0700));int fd=openat(a,"sub/a.c",O_WRONLY|O_CREAT|O_EXCL,0600);assert(fd>=0);
    const char source[]="int answer(void){return 42;}\n";assert(write(fd,source,sizeof source-1)==(ssize_t)(sizeof source-1));close(fd);
    mulib_treesync_manifest first=MULIB_TREESYNC_INIT,second=MULIB_TREESYNC_INIT,empty=MULIB_TREESYNC_INIT;
    assert(!mulib_treesync_scan(a,&s,20,1u<<20,&first)&&first.count==1);assert(!mulib_treesync_digest(&first,key1));
    unsigned char wire[8192];size_t wire_n;mulib_treesync_manifest decoded=MULIB_TREESYNC_INIT;
    assert(!mulib_treesync_encode(&first,wire,sizeof wire,&wire_n));
    for(size_t cut=0;cut<wire_n;++cut)assert(mulib_treesync_decode(&decoded,wire,cut,20,1u<<20)<0&&!decoded.entries);
    assert(!mulib_treesync_decode(&decoded,wire,wire_n,20,1u<<20));
    assert(!mulib_treesync_digest(&decoded,key2)&&!memcmp(key1,key2,32));mulib_treesync_free(&decoded);
    wire[56]='.';wire[57]='.';wire[58]='/';assert(mulib_treesync_decode(&decoded,wire,wire_n,20,1u<<20)<0);

    assert(!mulib_treesync_materialize(b,&s,first.entries));assert(!mulib_treesync_scan(b,&s,20,1u<<20,&second));assert(!mulib_treesync_digest(&second,key2)&&!memcmp(key1,key2,32));
    mulib_treesync_entry parent=first.entries[0];parent.path="sub";
    mulib_treesync_manifest flat={&parent,1,1,parent.size};
    assert(!mulib_treesync_apply(b,&s,&second,&flat));assert(!mulib_treesync_apply(b,&s,&flat,&second));
    unsigned changes=0;assert(!mulib_treesync_diff(&first,&second,diff_callback,&changes)&&!changes);assert(!mulib_treesync_diff(&empty,&first,diff_callback,&changes)&&changes==1);
    mulib_toolchain_file tf[2]={{"bin/cc",{1}},{"lib/cc",{2}}},rev[2]={tf[1],tf[0]};
    assert(!mulib_toolchain_fingerprint("x86_64-linux-gnu","1",tf,2,key1));assert(!mulib_toolchain_fingerprint("x86_64-linux-gnu","1",rev,2,key2)&&!memcmp(key1,key2,32));
    assert(!mulib_toolchain_fingerprint("aarch64-linux-gnu","1",rev,2,key2)&&memcmp(key1,key2,32));
    char full[300];snprintf(full,sizeof full,"%s/sub/a.c",src);assert(!mulib_toolchain_hash_file(full,1000,key1));
    assert(!symlinkat("/tmp",b,"bad"));mulib_treesync_entry wrong=first.entries[0];wrong.path="bad/escape";
    assert(mulib_treesync_materialize(b,&s,&wrong)<0);assert(mulib_treesync_scan(b,&s,20,1u<<20,&empty)==-ENOTSUP);assert(!unlinkat(b,"bad",0));
    /* Real compilation from materialized inputs using configured test compiler. */
    pid_t pid=fork();assert(pid>=0);
    if(!pid){if(fchdir(b))_exit(125);const char *compiler=getenv("REMOTECC_TEST_CC");if(!compiler||!*compiler)compiler="cc";execlp(compiler,compiler,"-c","sub/a.c","-o","sub/a.o",(char *)NULL);_exit(127);}
    int status;assert(waitpid(pid,&status,0)==pid&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
    fd=openat(b,"sub/a.o",O_RDONLY);assert(fd>=0);unsigned char object[65536];ssize_t count=read(fd,object,sizeof object);assert(count>0);close(fd);
    assert(!mulib_contentstore_put(&s,object,(size_t)count,key1));assert(!mulib_actioncache_put(&cache,key2,key1));assert(!mulib_actioncache_get(&cache,key2,hash)&&!memcmp(hash,key1,32));
    assert(!mulib_treesync_delete(b,"sub/a.c"));assert(mulib_treesync_delete(b,"../escape")==-EINVAL);
    assert(!unlinkat(b,"sub/a.o",0));assert(!unlinkat(a,"sub/a.c",0));assert(!unlinkat(a,"sub",AT_REMOVEDIR));assert(!unlinkat(b,"sub",AT_REMOVEDIR));close(a);close(b);
    mulib_treesync_free(&first);mulib_treesync_free(&second);mulib_treesync_free(&empty);
    assert(!mulib_actioncache_remove(&cache,key2));assert(!mulib_actioncache_remove(&cache,action));
    /* Detect corrupt bytes instead of returning a cache hit. */
    char name[65];mulib_rc_hex_(digest,name);fd=openat(s.dirfd,name,O_WRONLY|O_TRUNC);assert(fd>=0&&write(fd,"bad",3)==3);close(fd);
    assert(mulib_contentstore_get(&s,digest,&bytes,&n)==-EBADMSG);
    DIR *dir=fdopendir(dup(s.dirfd));assert(dir);struct dirent *entry;while((entry=readdir(dir)))if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,".."))assert(!unlinkat(s.dirfd,entry->d_name,0));closedir(dir);
    mulib_actioncache_close(&cache);mulib_contentstore_close(&s);assert(!rmdir(blob)&&!rmdir(map)&&!rmdir(src)&&!rmdir(dst)&&!rmdir(root));
}
int main(void){budgets_and_leases();worksteal();scheduler();networking();wire();storage();puts("RemoteCC kernels: OK");return 0;}
