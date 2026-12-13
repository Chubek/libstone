# MuLIB module and composition guide

[Manuals](README.md) · [Complete alphabetical index](index.md) · [Integration](integration.md)

MuLIB has 1164 implemented C11 modules. Every implemented module has a corresponding
`manual/mulib-<name>.md` and `examples/modules/<name>.c`. The machine-readable
inventory is `MANIFEST.yaml`. Names are not promises of full external standards;
consult each manual's exact supported syntax, errors, and limits.

## New module groups

| Area | Modules |
| --- | --- |
| Memory and portability | [alloc](mulib-alloc.md), [mempool](mulib-mempool.md), [strpool](mulib-strpool.md), [memtkx](mulib-memtkx.md), [port](mulib-port.md) |
| Parsing | [parsec](mulib-parsec.md), [peg](mulib-peg.md), [regex](mulib-regex.md), [atn](mulib-atn.md), [glr](mulib-glr.md), [sppf](mulib-sppf.md), [gss](mulib-gss.md) |
| Trees and streams | [ast](mulib-ast.md), [visitor](mulib-visitor.md), [listener](mulib-listener.md), [evtstream](mulib-evtstream.md), [lazystream](mulib-lazystream.md) |
| Tree schema compilation | [Zephyr ASDL](mulib-asdl.md): parsec parsing, macro/inline schemas, S-expressions, YANTLR and standalone C99 |
| Linguistic algorithms | [hyphen](mulib-hyphen.md), [orhoconv](mulib-orhoconv.md), [spellcheck](mulib-spellcheck.md), [weighted-edit-distance](mulib-weighted-edit-distance.md), [bktree](mulib-bktree.md) |
| Automata and persistence | [DFA/NFA conversion](mulib-dfa.md), [selectable disk-cache indexes](mulib-cache.md) |
| Vector drawing computations | [2dgeom](mulib-2dgeom.md): Bezier paths and DSL; [Cassowary](mulib-cassowary-solver.md): prioritized linear constraints |
| Configuration | [confuse](mulib-confuse.md), [ini](mulib-ini.md), [toml](mulib-toml.md) |
| Structured data | [json](mulib-json.md), [yaml](mulib-yaml.md), [toml](mulib-toml.md), [template](mulib-template.md), [xml](mulib-xml.md), [xpath](mulib-xpath.md) |
| Documents and graphics | [html](mulib-html.md), [css](mulib-css.md), [markdown](mulib-markdown.md), [svg](mulib-svg.md), [graphviz](mulib-graphviz.md), [vector algebra](mulib-vector.md) |
| Graphics math and geometry | [linalg](mulib-linalg.md), [simdmath](mulib-simdmath.md), [cgeom](mulib-cgeom.md), [collision](mulib-collision.md), [geosolve](mulib-geosolve.md) |
| Rendering and GUI | [GLX](mulib-glx.md), [headless Vulkan](mulib-glx-vulkan.md), [ShaderX](mulib-shaderx.md), [VectGFX](mulib-vectgfx.md), [raytracing](mulib-raytracing.md), [ImmGTK](mulib-immgtk.md) |
| MPEG media | [MiniMPEG](mulib-minimpeg.md), with separate MP3 and video APIs |
| Storage and native formats | [archive](mulib-archive.md), [mmfile](mulib-mmfile.md), [kvdb](mulib-kvdb.md), [elf](mulib-elf.md), [dynload](mulib-dynload.md), [drm](mulib-drm.md) |
| SQLite-file database | [SQL engine](mulib-sqlite.md), [record/B-tree format](mulib-sqlite-format.md), [snapshot pager](mulib-sqlite-pager.md); implemented profile, not full SQLite compatibility |
| Binary inspection and packing | [ELF/COFF/PE/Mach-O stack](binary-formats.md), [shared objdump](mulib-objdump.md), [terminal styles](mulib-termstyle.md) |
| Windows binary translation | [Shiraz](mulib-shiraz.md): AMD64 PE/COFF interpretation, helper-based ELF AOT, Windows runtime libraries and Registry |
| Terminals | [terminfo](mulib-terminfo.md), [termkey](mulib-termkey.md), [termutils](mulib-termutils.md), [vterm](mulib-vterm.md), [tui](mulib-tui.md), [readline](mulib-readline.md), [VGA text buffer](mulib-vgabuffer.md) |
| Terminal editors | [gap/rope/piece-table buffers](mulib-edbuf.md), [CSS terminal styles](mulib-termstyle.md), [incremental syntax backend](mulib-termsyn.md) |
| Portable code generation | [XMacIR](mulib-xmacir.md), [CAPASM](mulib-capasm.md), [Termscript](mulib-termscript.md) |
| Financial prediction | [FinPRED](finpred.md), [StayMatch](mulib-staymatch.md), [AsOf](mulib-asof.md), [RuleEval](mulib-ruleeval.md) |
| Native foreign interfaces | [runtime-typed SysV calls and closures](mulib-dynbox.md), [shared libraries and typed symbols](mulib-dynload.md); platform/type profiles are explicit |
| Protocols | [uri](mulib-uri.md), [http](mulib-http.md), [rpc](mulib-rpc.md), [dbus](mulib-dbus.md) |
| IP addresses | [IPv4](mulib-inet4.md), [IPv6](mulib-inet6.md), [historical inte6 header](mulib-inte6.md), [address lookup](mulib-getaddr.md) |
| Input and devices | [input](mulib-input.md), [evdev](mulib-evdev.md), [keyremap](mulib-keyremap.md), [marionette](mulib-marionette.md), [udev](mulib-udev.md), [vdev](mulib-vdev.md), [kvm](mulib-kvm.md) |
| Desktop integration | [wayland](mulib-wayland.md), [wlroots geometry](mulib-wlroots.md), [xlib](mulib-xlib.md) |
| Linux notebook desktop | [Bounded notebook, scene, window policy, X11 and Wayland overlay](notebook-desktop.md) |
| Runtime utilities | [minivm](mulib-minivm.md), [minish](mulib-minish.md), [Python bindings generator](mulib-pybind.md), [Ruby bindings generator](mulib-rubybind.md) |
| Indexes and differences | [avl](mulib-avl.md), [b+tree](mulib-b+tree.md), [hattrie](mulib-hattrie.md), [txtdiff](mulib-txtdiff.md), [mmdiff](mulib-mmdiff.md) |
| DNS | [wire format](mulib-dns.md), [client](mulib-dnsclient.md), [cache](mulib-dnscache.md), [resolver](mulib-dnsresolver.md), [nameserver](mulib-nameserver.md), [historical dnsnmeserver facade](mulib-dnsnmeserver.md) |
| HTTP applications | [webclient](mulib-webclient.md), [webframework](mulib-webframework.md), [fileserver](mulib-fileserver.md), [reverse proxy](mulib-revproxy.md), [minicurl](mulib-minicurl.md), [miniwget](mulib-miniwget.md), [minincat](mulib-minincat.md) |
| HTTP and wire protocols | [REST, GraphQL, JSON-RPC, SOAP, gRPC-Web, SSE and WebSocket](api-kernels.md) |
| OpenCode V2 | [Schema-derived C client and read-only Mune binding](mulib-opencode-client.md) |
| Weblets and messaging | [MuW3 client](mulib-muw3.md), [Mune/lmuw3 engine](mulib-muw3-mune.md), [muw3lib service and protocol adapters](../library/muw3lib/README.md), [MicroChan protocol and daemon](mulib-microchan.md) |
| Model Context Protocol | [MCP client](mulib-mcp-client.md) and [server](mulib-mcp-server.md): discovery, tools, resources, prompts, and completion over stdio, with optional legacy handshake; [MCP HTTP](mulib-mcp-http.md) adds bounded current Streamable HTTP framing |
| Markup IR | [Tree, token stream, stand-off spans, graph and bridge](markup-ir.md): byte-preserving markup representations and checked conversions |
| Native TLS and cryptography | [TLS 1.3](mulib-tls.md), [X.509](mulib-x509.md), [signatures](mulib-signature.md), [X25519](mulib-x25519.md), [AES-GCM](mulib-aes-gcm.md), [HKDF](mulib-hkdf.md), [entropy](mulib-entropy.md), [DER](mulib-der.md) |
| Mail and file transfer | [FTP client](mulib-ftpclient.md), [FTP server](mulib-ftpserver.md), [SMTP client](mulib-smtpclient.md), [SMTP server](mulib-smtpserver.md), [IMAP server](mulib-imapserver.md), [IMAP client (impaclient)](mulib-impaclient.md) |
| Events and native OS | [asyncio](mulib-asyncio.md), [epoll](mulib-epoll.md), [select](mulib-select.md), [eventfd](mulib-eventfd.md), [timerfd](mulib-timerfd.md), [perf](mulib-perf.md), [signal](mulib-signal.md), [syscall](mulib-syscall.md), [fswatch](mulib-fswatch.md) |
| Tasks and services | [taskpool](mulib-taskpool.md), [taskdag](mulib-taskdag.md), [parallel](mulib-parallel.md), [pipeline](mulib-pipeline.md), [process](mulib-process.md), [cron](mulib-cron.md), [initsys](mulib-initsys.md) |
| Filesystem abstractions | [VFS](mulib-vfs.md), [FUSE adapter](mulib-fuse.md), [procfs](mulib-procfs.md), [sysfs](mulib-sysfs.md), [devfs](mulib-devfs.md), [pathdb](mulib-pathdb.md) |
| C/C++ preprocessing | [MetaPP](mulib-metapp.md), with configurable includes and MuLIB-linked native plugins |
| Compiler transformations | [MIR](mulib-mir.md), [C machine](mulib-cmachine.md), [VM weaving](mulib-vmweave.md), [C weaving](mulib-ccweave.md), [tree selection](mulib-muburg.md), [instruction scheduling](mulib-isched.md), [egraph](mulib-egraph.md), [rewrite](mulib-rewrite.md) |
| Native compiler pipeline | [MicroCC](mulib-microcc.md), [Sea of Nodes](mulib-clickir.md), [A-normal form](mulib-anfir.md), [gated memory SSA](mulib-gssair.md), [dependency IR](mulib-depir.md), [superblocks](mulib-superblocks.md), [machine targets](mulib-machine.md), [low-level optimization](mulib-lowopt.md) |
| Machine code | [dsymspec](mulib-dsymspec.md), [assembler](mulib-assembler.md), [emitter](mulib-emitter.md), [linker](mulib-linker.md), [JIT](mulib-jit.md), [dynamic calls](mulib-dyncall.md) |
| Embedded languages and tools | [MicroJS](mulib-microjs.md), [Datalog](mulib-datalog.md), [Perl POD](mulib-perlpod.md), [microaudio](mulib-microaudio.md), [browser tools](mulib-browsertools.md) |
| Browser automation | [Prowse protocols](mulib-prowse-protocol.md), [Prowse control and lprowse Lua DSL](mulib-prowse-control.md), [15-language editor profiles](../library/librl/README.md) |
| Granular web and pricing | [67-module composition guide](web-primitives.md): money/history/forecast baselines, extraction, bounded HTML/CSS, browser storage/events and static document loading |

The [YANTLR core](mulib-yantlr.md) implements the `.y1` host language, explicit
provider linking and artifact generation. An opt-in
[standard library](../library/yantlr/README.md) supplies value utilities,
diagnostics, staged output and PEG/EBNF parsing through explicit bindings.
Native modules document platform restrictions. Protocol modules are
focused building blocks, not a claim of complete standards conformance, TLS,
authentication, or safe public deployment.

See [extension layers](extension-layers.md) for database storage, binary objects,
TeX/layout and container lifecycle composition and their explicit limits.

## VCS, network and IPC extensions

| Area | Modules and implemented profiles |
| --- | --- |
| Git and versioned content | [git](mulib-git.md): SHA-1 identities/pkt-lines; [vcsrepo](mulib-vcsrepo.md): bounded object store/refs; [vcspack](mulib-vcspack.md): PACK v2 stored-zlib profile; [vcdiff](mulib-vcdiff.md): RFC 3284 default-table decoding; [vcscommit](mulib-vcscommit.md) and [vcscomitt](mulib-vcscomitt.md): commit builders |
| Byte and packet transport | [xtks](mulib-xtks.md): checked stream callbacks; [packetstream](mulib-packetstream.md): incremental framing; [tunnel](mulib-tunnel.md): duplex relay; [datagram](mulib-datagram.md): native UDP; [abstun](mulib-abstun.md): packet callbacks; [tuntap](mulib-tuntap.md): Linux devices |
| Protocol composition | [https](mulib-https.md): HTTP over verified TLS backend; [socks5](mulib-socks5.md): method/address codecs; [v2rayproto](mulib-v2rayproto.md): VLESS v0 request headers; [sshconnection](mulib-sshconnection.md): pinned SSH, authentication and channel dispatch; [sshclient](mulib-sshclient.md) and [sshserver](mulib-sshserver.md): low-level role helpers |
| Crypto backend integration | [obs4](mulib-obs4.md): authenticated obfs4 lifecycle; [shadowsocks](mulib-shadowsocks.md): SIP004 AEAD chunk framing; [openvpn](mulib-openvpn.md): data envelopes/authenticated replay window |
| Peer formats | [ipfs](mulib-ipfs.md): CIDv1 and block verification; [bittorrent](mulib-bittorrent.md): v1 peer-wire messages; [p2pproto](mulib-p2pproto.md): multistream-select records |
| Packet policy | [packetfiter](mulib-packetfiter.md): IP metadata; [packetrules](mulib-packetrules.md): prefix/protocol/port rules; [packetvm](mulib-packetvm.md): bounded filter interpreter |
| Native OS and IPC | [netdevice](mulib-netdevice.md): interfaces; [filectl](mulib-filectl.md): flags/locks; [shm](mulib-shm.md): System V shared memory; [mqueue](mulib-mqueue.md): System V queues; [schedutils](mulib-schedutils.md): scheduler/deadline helpers |
| Remote filesystem | [netfs](mulib-netfs.md): serialized FUSE requests with a remote VFS backend and blocking stream adapters |

The existing filenames `vcscomitt`, `packetfiter`, and `obs4` are retained.
`xtks` means X transport toolkit. Netfs mounts into MuLIB's VFS; the existing
FUSE abstraction provides request dispatch rather than a host-kernel mount.
Transport and cryptographic backends remain explicit, with no mandatory
third-party library dependencies.

## Dependency ownership

MuLIB does not automatically turn on dependency implementation switches.
This avoids duplicate symbols when independent modules share a dependency.
An application may put all implementation switches in one C11 source file,
before including any header, and include declarations everywhere else.

For JSON and consumers of its value model, the foundation is:

```c
#define MULIB_IMPL_STRBUF
#define MULIB_IMPL_UTF8
#define MULIB_IMPL_PARSEC
#define MULIB_IMPL_JSON
#include <mulib-json.h>
```

Add the consumer's switch and header in that same translation unit. Its manual
may list additional dependencies. A JSON value is owned by its creator until a
successful append/set transfers ownership. Borrowed children must not be freed
separately. Strings and object keys are length-delimited and may contain NUL.
Serialize to an owned `char *` and release it with `free`.

Memory allocators are per-instance value objects, never process-global hooks.
For example, passing a `mulib_memtkx_allocator` view to a memory pool or string
pool measures its real allocations. The tracker must outlive those objects.

## Validation

See [header hardening](hardening.md) for failure-atomic constructors/decoders,
alias-safe growth, allocation-failure sweeps and optional mutation fuzzing.

`python3 tools/check.py` validates inventory, runs examples and focused tests,
compiles headers in isolation with their transitive dependencies, and checks
all implementations together. Declaration-only C++17 inclusion is checked when
a C++ compiler is available. Tests of wire encoders and OS failure paths are
not a claim of interoperability with every service or hardware device.

The C implementation is the supported implementation target. Linux device modules
use native APIs. Wayland/Xlib client helpers optionally load their native runtimes;
their pure utilities do not require those libraries. Build and runtime platform
restrictions are documented per module, and hardware is not required for the
normal test suite.

The separate-translation-unit `tests/composition.c` also exercises one value
model across JSON parsing, YAML emission/parsing, TOML emission/parsing, and
template rendering, alongside tracked memory pools, interned strings, and
numerical vectors. This checks real cross-module reuse rather than merely
including unrelated headers in one file.

`tests/extensions.c` exercises an in-memory VFS through a fileserver, router and
HTTP wire exchange, downloads binary data with `miniwget`, and evaluates a
downloaded expression with MicroJS. Its implementations live in a separate
translation unit. Transport is an explicit local callback; this test demonstrates
composition without claiming socket, TLS or remote-service interoperability.
## Unicode, fonts and page layout

| Module | Responsibility | Direct dependencies |
| --- | --- | --- |
| [sysfonts](mulib-sysfonts.md) | Fontconfig discovery, matching and private application fonts | dynload |
| [uniproc](mulib-uniproc.md) | UTF conversion and ICU normalization, casing, properties | dynload, utf8 |
| [uniname](mulib-uniname.md) | Unicode names and reverse lookup | uniproc |
| [bidi](mulib-bidi.md) | Unicode paragraph levels and visual directional runs | uniproc |
| [unibreak](mulib-unibreak.md) | Line, grapheme, word and sentence boundaries | uniproc |
| [fontshape](mulib-fontshape.md) | HarfBuzz shaping, features and variable-font axes | dynload, utf8 |
| [fontdraw](mulib-fontdraw.md) | FreeType glyph bitmaps and scalable outlines | dynload |
| [distfield](mulib-distfield.md) | Linear-time Euclidean alpha-mask distance fields | none |
| [stylesheet](mulib-stylesheet.md) | Typed styles, inheritance and specificity cascade | css |
| [pglayout](mulib-pglayout.md) | Page objects, block flow, wrapping and JSON/YAML persistence | bidi, fontshape, json, stylesheet, unibreak, yaml |

ICU, Fontconfig, HarfBuzz and FreeType are optional runtime backends, with no
mandatory build-time dependencies. Their APIs report unavailability rather than
substituting approximate algorithms. Distfield and stylesheet are native MuLIB
implementations; page objects and serialization also work without native backends.
Font/native-runtime capabilities and the focused page/style grammar are documented
separately in each manual. Applications own implementation-switch placement.

`python3 tools/check_text.py --require-backends` runs strict focused tests,
standalone examples, C++ declarations and optional native ABI comparisons.
Add `--sanitizers` for ASan/UBSan; `CC=clang CXX=clang++` selects Clang.
See [text-stack hardening](text-hardening.md) for the regression matrix,
resource limits and remaining verification boundaries.
