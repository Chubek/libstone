/* SPDX-License-Identifier: GPL-2.0 */
#include <linux/bpf.h>
#include <linux/if_ether.h>
#include <linux/in.h>
#include <bpf/bpf_endian.h>
#include <bpf/bpf_helpers.h>

#include "policy.h"

char LICENSE[] SEC("license") = "GPL";

struct {
    __uint(type, BPF_MAP_TYPE_LPM_TRIE);
    __uint(max_entries, ARCHBOX_CIDR_LIMIT);
    __uint(map_flags, BPF_F_NO_PREALLOC | BPF_F_RDONLY_PROG);
    __type(key, struct archbox_cidr_key);
    __type(value, __u32);
} allowed SEC(".maps"), denied SEC(".maps");

SEC("cgroup/dev")
int archbox_devices(struct bpf_cgroup_dev_ctx *ctx)
{
    if ((ctx->access_type & 0xffff) != BPF_DEVCG_DEV_CHAR ||
        (ctx->access_type >> 16) & BPF_DEVCG_ACC_MKNOD)
        return 0;

    /* null, zero, full, random, urandom, and the controlling terminal. */
    if (ctx->major == 1)
        return ctx->minor == 3 || ctx->minor == 5 || ctx->minor == 7 ||
               ctx->minor == 8 || ctx->minor == 9;
    return ctx->major == 5 && ctx->minor == 0;
}

SEC("cgroup/sock_create")
int archbox_inet_sockets(struct bpf_sock *sock)
{
    const __u32 stream = 1; /* SOCK_STREAM */
    const __u32 datagram = 2; /* SOCK_DGRAM */
    return (sock->type == stream && sock->protocol == IPPROTO_TCP) ||
           (sock->type == datagram && sock->protocol == IPPROTO_UDP);
}

static __always_inline int peer_allowed(struct __sk_buff *skb, int ingress)
{
    struct archbox_cidr_key key = {};
    if (skb->protocol == bpf_htons(ETH_P_IP)) {
        key.family = ARCHBOX_IPV4;
        key.prefixlen = 64;
        if (bpf_skb_load_bytes_relative(skb, ingress ? 12 : 16, key.address, 4,
                                        BPF_HDR_START_NET) != 0)
            return 0;
    } else if (skb->protocol == bpf_htons(ETH_P_IPV6)) {
        key.family = ARCHBOX_IPV6;
        key.prefixlen = 160;
        if (bpf_skb_load_bytes_relative(skb, ingress ? 8 : 24, key.address, 16,
                                        BPF_HDR_START_NET) != 0)
            return 0;
    } else {
        return 0;
    }

    if (bpf_map_lookup_elem(&denied, &key))
        return 0;
    return bpf_map_lookup_elem(&allowed, &key) != 0;
}

SEC("cgroup_skb/ingress")
int archbox_ingress(struct __sk_buff *skb)
{
    return peer_allowed(skb, 1);
}

SEC("cgroup_skb/egress")
int archbox_egress(struct __sk_buff *skb)
{
    return peer_allowed(skb, 0);
}
