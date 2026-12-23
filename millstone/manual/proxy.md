# Linux proxy kernels

From millstone run `make check-proxy`. This compiles both examples and the
isolated integration test and exercises the unprivileged suite. Use Linux,
glibc, Linux UAPI headers, C11 and `-Ikernels`. Define `_GNU_SOURCE` before
system headers. No eBPF, third-party proxy library or root access is needed
for the stream path.

## Try a local SOCKS5 session

In three terminals with the same working directory run one command each.

```sh
python3 -m http.server 8000 --bind 127.0.0.1 --directory manual
./build/mulib-proxy-local --serve
curl --noproxy "" --proxy socks5h://127.0.0.1:1080 http://127.0.0.1:8000/proxy.md
```

[The server](../examples/mulib-proxy-local.c) handles one connection and exits.
Only the IPv4 loopback endpoint on port 8000 is allowed. SOCKS5 method 0
provides no authentication or encryption. Keep this listener private. The
example sets socket timeouts before reading the greeting. For concurrent
clients provide separate workers or drive relay states from a level-triggered
event loop. Never run blocking handshakes on the event loop.

## Embedding

Define implementation switches in exactly one C translation unit before the
first include. Each new header names its switch. For example, the following
client returns an owned descriptor or a negative errno value.

```c
#define _GNU_SOURCE
#define MULIB_IMPL_PROXY_ENDPOINT
#define MULIB_IMPL_PROXY_IO
#define MULIB_IMPL_SOCKS5
#define MULIB_IMPL_SOCKS
#define MULIB_IMPL_HTTP_PROXY
#define MULIB_IMPL_PROXY_POLICY
#define MULIB_IMPL_PROXY
#include "mulib-proxy.h"

int dial(void)
{
    mulib_proxy_endpoint_t gateway = {"127.0.0.1",1080};
    mulib_proxy_endpoint_t target = {"127.0.0.1",8000};
    return mulib_proxy_open(MULIB_PROXY_SOCKS5, &gateway, &target,
                            NULL, 0, 5000);
}
```

Use the switch list in [test-proxy-linux.c](../tests/test-proxy-linux.c)
for a combined implementation. Other translation units include declarations
only. Existing DNS, Netlink, conntrack, network namespace, TUN/TAP, netpolicy,
SOCKS5 and uIP APIs retain their own return conventions.

New operations normally return zero on success or negative errno on failure.
Length results count bytes. Use disjoint input and output buffers and discard
output on error. Views borrow input until its storage changes. Each descriptor,
session and mutable buffer needs one owner at a time. Close caller-owned sockets
on handshake failure. A partial write or read cannot be undone.

## Transport contracts

| Header under kernels | Contract |
|---|---|
| mulib-proxy-endpoint.h | Copy a host of 1–255 bytes and a host-order port of 1–65535. Use unbracketed IPv6. Authority formatting adds brackets and returns length excluding NUL. |
| mulib-proxy-io.h | Exact blocking socket transfer with EINTR retry. The writing flag selects send. EOF before completion returns -ECONNRESET. |
| mulib-proxy.h | Direct, HTTP, SOCKS4/4a and SOCKS5 dialing. Pass NULL upstream for direct. Timeout in milliseconds applies per socket operation, zero disables it. Resolver time and total handshake time are unbounded. |
| mulib-proxy-policy.h | Build binary IPv4/IPv6 rules with inclusive port bounds. First matching rule wins. Unmatched and IPv4-mapped IPv6 addresses are denied. NULL rules and count zero explicitly disable filtering in open. |
| mulib-proxy-server.h | One SOCKS5 CONNECT on a borrowed client socket. Nonempty rule list required. Closes its upstream. BIND and UDP ASSOCIATE server commands are rejected. |
| mulib-socks.h | Client CONNECT, version 4 or 5. Empty SOCKS4 user ID. Version 5 supports no-auth and UDP ASSOCIATE. Domain names are passed upstream. UDP codecs reject fragmentation and return a payload offset into input on decode. |
| mulib-proxy-udp.h | After mulib_socks_associate, connect a separate UDP socket to the returned relay and keep the TCP control socket open. Send needs distinct scratch space for payload and up to 262 header bytes. Receive strips the header in place. Both return payload bytes. |
| mulib-http-proxy.h | Plain HTTP/1.0 or 1.1 CONNECT client. Reads through the first CRLF CRLF within 8192 bytes and requires a 2xx status. No authentication, TLS termination or interim response handling. |
| mulib-proxy-dns.h | Supply mulib_proxy_dns and a pointer to a connected TCP fd to mulib_dnsclient_exchange. Two-byte big-endian framing, up to 65535 bytes. Returns DNS status codes. Discard the connection after any failed exchange. |
| mulib-relay.h | Zero-initialize mulib_relay_t. Two 16 KiB lanes retain short writes. Step returns 0 active, 1 fully drained, negative error. Query events for sides 0 and 1 after every step. Run uses poll internally, returns 0 on completion, -ETIMEDOUT on idle timeout. Negative idle time waits indefinitely. Neither socket is closed. |

Policy checks the actual resolved socket peer before connect. In upstream mode
this is the gateway. Enforce final destinations at that gateway. DNS lookups
can occur before filtering. The existing mulib-netpolicy.h URL helper performs
lexical checks only. Protect untrusted name resolution separately.

## Linux control plane

Run `./build/mulib-proxy-plan` to print the candidate transaction from
[the planning example](../examples/mulib-proxy-plan.c). The example makes
no configuration changes. The optional `make check-proxy-live` target creates
a fresh network namespace before mutation. It needs permission to unshare
a network namespace, CAP_NET_ADMIN, Netlink, TUN, nftables at /usr/sbin/nft
and the kernel queue and TPROXY facilities. Missing features fail the test.
It exercises setup and teardown. It does not simulate a routed WAN.

1. For a selected namespace, save the current thread namespace handle and use
   mulib_netns_enter before opening sockets. Restore it and close both handles.
   Prefer an isolated single-threaded worker.
2. For TPROXY call mulib_tproxy_enable before bind, with AF_INET or AF_INET6.
   Enable UDP ancillary data for datagrams. Use mulib_tproxy_destination on
   accepted TCP sockets with redirect zero for TPROXY or one for NAT REDIRECT.
   mulib_tproxy_recv returns a byte count and source and original destination.
   Truncated datagrams are consumed and rejected. Use a separate outbound mark
   and exclude the proxy from any local rerouting rules.
3. For each family install the local route first and the mark rule second with
   mulib_rtnetlink_proxy. Supply an unused table 1–252, nonzero mark, priority
   and loopback index. Set rule to 0 for the route or 1 for the rule. Set add
   to 1 to create, 0 to delete. Roll back only entries installed by this call
   sequence. The existing mulib-rtnl-* headers manage links and route dumps.
4. mulib_nft_script emits an inet prerouting table named mulib_ID for a single
   destination port. REDIRECT handles TCP. TPROXY and QUEUE handle TCP and UDP.
   The to argument selects listener port or queue number. Output length excludes
   NUL. Review the interface scope before deployment. All inbound interfaces
   are covered, locally generated OUTPUT traffic is outside this profile.
   mulib_nft_apply accepts trusted nft language only. Check with flag 1 before
   applying with 0. Remove only your own table with remove=1 before withdrawing
   policy rules and routes in reverse order. No global ruleset flush is used.
5. For NFQUEUE initialize MULIB_NETLINK_INIT, bind with mulib_netfilter_queue_bind,
   set mulib_nfqueue_copy before sending traffic to the queue, then receive with
   mulib_netlink_receive and iterate messages with mulib_netlink_foreach.
   mulib_nfqueue_parse returns a queue number, host-order ID and borrowed bytes.
   Packets can be truncated to the configured copy range. Issue one verdict per
   notification with mulib_nfqueue_verdict (0 drop, 1 accept). Success means
   submitted. Remove queue rules before mulib_netlink_close. Use a dedicated
   socket for mulib_conntrack_dump and other control-plane queries.

## TUN and userspace packets

Start with MULIB_TUNTAP_INIT, open in TUN mode and obtain mulib_tuntap_backend.
Configure link MTU, addresses and routing externally. Pass a buffer at least
the configured MTU to mulib_ipstack_once. It processes one packet, returns 1
on would-block, propagates backend or parser errors, or returns the callback
result. The callback must consume or copy borrowed packet data before returning.
Use a separate scratch buffer for mulib_ipstack_reply and close the TUN handle
after the last operation.

mulib-packet.h composes uIP checksums and parsers for unfragmented IPv4 TCP
and UDP. UDP construction needs 28 bytes plus at most 65507 payload bytes.
The reply helper swaps IPv4 addresses and UDP ports. TCP segment delivery
requires a separate transport implementation for reassembly, retransmission
and congestion control. For Ethernet TAP use the existing mulib-ustack-tuntap.h
adapter. Neither adapter is a complete TCP tun2socks daemon.

## Validation

The default suite checks protocol framing, rejection cases, a socketpair and
loopback SOCKS5 session, half-close propagation, UDP metadata, DNS transport,
packet corruption, an in-memory TUN adapter and synthetic queue attributes.
[The separate live test](../tests/proxy-live.c) requires host kernel support.
