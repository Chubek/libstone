/** @file mulib-lan-discovery.h
 * @brief Authenticated UDP discovery query/offer codec with nonce correlation.
 * Define MULIB_IMPL_LAN_DISCOVERY in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_LAN_DISCOVERY_H
#define MULIB_LAN_DISCOVERY_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-cryptohash.h"
#include "mulib-net-udp.h"
#ifdef __cplusplus
extern "C" {
#endif
#define MULIB_LAN_DISCOVERY_SIZE 100
typedef enum { MULIB_LAN_QUERY=1,MULIB_LAN_OFFER=2 } mulib_lan_kind;
typedef struct mulib_lan_discovery { mulib_lan_kind kind; uint64_t nonce,worker; uint32_t slots,ttl_ms; uint16_t port; unsigned char toolchain[32]; } mulib_lan_discovery;
int mulib_lan_discovery_encode(const mulib_lan_discovery *,const unsigned char key[32],unsigned char out[MULIB_LAN_DISCOVERY_SIZE]);
int mulib_lan_discovery_decode(mulib_lan_discovery *,const unsigned char key[32],const void *data,size_t length,uint64_t expected_nonce);
int mulib_lan_discovery_send(const mulib_net_udp *,const mulib_net_udp_address *,const mulib_lan_discovery *,const unsigned char key[32]);
int mulib_lan_discovery_receive(const mulib_net_udp *,mulib_net_udp_address *,mulib_lan_discovery *,const unsigned char key[32],uint64_t expected_nonce);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_LAN_DISCOVERY) && !defined(MULIB_LAN_DISCOVERY_IMPLEMENTED)
#define MULIB_LAN_DISCOVERY_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include "detail/mulib-remote-core.h"
static int mulib_lan_valid_(const mulib_lan_discovery *m){
    if(!m||!m->nonce)return 0;
    if(m->kind==MULIB_LAN_QUERY){unsigned char zero[32]={0};return !m->worker&&!m->slots&&!m->ttl_ms&&!m->port&&!memcmp(m->toolchain,zero,32);}
    return m->kind==MULIB_LAN_OFFER&&m->worker&&m->slots&&m->port&&m->ttl_ms&&m->ttl_ms<=60000;
}
int mulib_lan_discovery_encode(const mulib_lan_discovery *m,const unsigned char key[32],unsigned char out[MULIB_LAN_DISCOVERY_SIZE]){
    if(!key||!out||!mulib_lan_valid_(m))return -EINVAL;
    unsigned char b[MULIB_LAN_DISCOVERY_SIZE]={0};memcpy(b,"RCD1",4);b[4]=(unsigned char)m->kind;mulib_rc_u64_(b+8,m->nonce);mulib_rc_u64_(b+16,m->worker);
    mulib_rc_u32_(b+24,m->slots);mulib_rc_u32_(b+28,m->ttl_ms);b[32]=(unsigned char)(m->port>>8);b[33]=(unsigned char)m->port;memcpy(b+36,m->toolchain,32);
    if(!mulib_blake2s(b,68,key,32,b+68,32))return -EIO;
    memcpy(out,b,sizeof b);return 0;
}
int mulib_lan_discovery_decode(mulib_lan_discovery *out,const unsigned char key[32],const void *data,size_t n,uint64_t nonce){
    if(!out||!key||!data||n!=MULIB_LAN_DISCOVERY_SIZE)return -EINVAL;
    const unsigned char *b=data;unsigned char tag[32];if(!mulib_blake2s(b,68,key,32,tag,32))return -EIO;
    unsigned diff=0;for(size_t i=0;i<32;++i)diff|=tag[i]^b[68+i];if(diff)return -EACCES;
    if(memcmp(b,"RCD1",4)||b[5]||b[6]||b[7]||b[34]||b[35])return -EPROTO;
    mulib_lan_discovery m;memset(&m,0,sizeof m);m.kind=(mulib_lan_kind)b[4];m.nonce=mulib_rc_get64_(b+8);m.worker=mulib_rc_get64_(b+16);
    m.slots=mulib_rc_get32_(b+24);m.ttl_ms=mulib_rc_get32_(b+28);m.port=(uint16_t)(((unsigned)b[32]<<8)|b[33]);memcpy(m.toolchain,b+36,32);
    if(!mulib_lan_valid_(&m)||(m.kind==MULIB_LAN_OFFER&&(!nonce||nonce!=m.nonce))||(m.kind==MULIB_LAN_QUERY&&nonce))return -EPROTO;
    *out=m;return 0;
}
int mulib_lan_discovery_send(const mulib_net_udp *s,const mulib_net_udp_address *a,const mulib_lan_discovery *m,const unsigned char key[32]){
    unsigned char b[MULIB_LAN_DISCOVERY_SIZE];int rc=mulib_lan_discovery_encode(m,key,b);return rc?rc:mulib_net_udp_send(s,a,b,sizeof b);
}
int mulib_lan_discovery_receive(const mulib_net_udp *s,mulib_net_udp_address *a,mulib_lan_discovery *m,const unsigned char key[32],uint64_t nonce){
    if(!a||!m)return -EINVAL;
    unsigned char b[MULIB_LAN_DISCOVERY_SIZE];size_t n=0;mulib_net_udp_address source;
    int rc=mulib_net_udp_receive(s,&source,b,sizeof b,&n);if(!rc)rc=mulib_lan_discovery_decode(m,key,b,n,nonce);if(!rc)*a=source;return rc;
}
#endif
