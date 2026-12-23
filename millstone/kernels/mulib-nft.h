/** @file mulib-nft.h
 * @brief Generate private nftables transactions and execute nft without a shell.
 * Define MULIB_IMPL_NFT once. See manual/proxy.md.
 */
#ifndef MULIB_NFT_H
#define MULIB_NFT_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-nftables.h"
enum mulib_nft_action { MULIB_NFT_REDIRECT, MULIB_NFT_TPROXY, MULIB_NFT_QUEUE };
#ifdef __cplusplus
extern "C" {
#endif
int mulib_nft_script(char *out, size_t cap, enum mulib_nft_action action,
                     unsigned id, unsigned port, unsigned to, uint32_t mark, int remove);
int mulib_nft_apply(const char *script, int check);
#ifdef __cplusplus
}
#endif
#endif

#if defined(MULIB_IMPL_NFT) && !defined(MULIB_NFT_IMPLEMENTED)
#define MULIB_NFT_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
int mulib_nft_script(char *out, size_t cap, enum mulib_nft_action action,
                     unsigned id, unsigned port, unsigned to, uint32_t mark, int remove)
{
  if (!out || !id || (unsigned)action>MULIB_NFT_QUEUE) return -EINVAL;
  int n;
  if (remove) n=snprintf(out,cap,"delete table inet mulib_%u\n",id);
  else {
    char expr[128];
    int nat=action==MULIB_NFT_REDIRECT;
    if (!port || port>65535 || to>65535 || (!to && action!=MULIB_NFT_QUEUE))
      return -EINVAL;
    if (nat) snprintf(expr,sizeof expr,"redirect to :%u",to);
    else if (action==MULIB_NFT_QUEUE) snprintf(expr,sizeof expr,"queue num %u",to);
    else {
      if (!mark) return -EINVAL;
      snprintf(expr,sizeof expr,"tproxy to :%u meta mark set %u accept",to,mark);
    }
    n=snprintf(out,cap,"create table inet mulib_%u\n"
      "add chain inet mulib_%u ingress_proxy { type %s hook prerouting priority %s; policy accept; }\n"
      "add rule inet mulib_%u ingress_proxy tcp dport %u %s\n",
      id,id,nat?"nat":"filter",nat?"dstnat":"mangle",id,port,expr);
    if (!nat && n>=0 && (size_t)n<cap) {
      int k=snprintf(out+n,cap-(size_t)n,
        "add rule inet mulib_%u ingress_proxy udp dport %u %s\n",id,port,expr);
      if (k<0) return -EINVAL;
      n+=k;
    }
  }
  return n<0 || (size_t)n>=cap ? -ENOSPC : n;
}

int mulib_nft_apply(const char *script, int check)
{
  if (!script || !*script) return -EINVAL;
  pid_t pid=fork();
  if (pid<0) return -errno;
  if (!pid) {
    if (check) execl("/usr/sbin/nft","nft","-c",script,(char *)NULL);
    else execl("/usr/sbin/nft","nft",script,(char *)NULL);
    _exit(127);
  }
  int status;
  while (waitpid(pid,&status,0)<0) if (errno!=EINTR) return -errno;
  if (!WIFEXITED(status)) return -EINTR;
  return WEXITSTATUS(status)==127 ? -ENOENT : WEXITSTATUS(status) ? -EIO : 0;
}
#endif
