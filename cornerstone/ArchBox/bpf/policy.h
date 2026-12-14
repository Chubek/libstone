/* SPDX-License-Identifier: GPL-2.0 */
#ifndef ARCHBOX_BPF_POLICY_H
#define ARCHBOX_BPF_POLICY_H

#include <linux/types.h>

#define ARCHBOX_CIDR_LIMIT 4096
#define ARCHBOX_IPV4 4
#define ARCHBOX_IPV6 6

/* LPM key data starts with a family discriminator, then network-order bytes. */
struct archbox_cidr_key {
    __u32 prefixlen;
    __u32 family;
    __u8 address[16];
};

#endif
