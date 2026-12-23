\page manual_os Operating System and Transports

# Operating System and Transports

## POSIX terminal lifecycle

The OS-facing TTyTk headers are deliberately explicit:

- `Winsize` reads and updates rows, columns, and pixel dimensions;
- `SignalTools` turns signals such as SIGWINCH into application events;
- `PsuedoTerm` wraps PTY creation, fork, read, write, and resize;
- `JobControl` manages process groups and foreground ownership;
- `FlowControl` handles throttling, backpressure, and XON/XOFF;
- `SerialPort` configures hardware terminals;
- `IPCTools` provides local process-to-process channels.

A full-screen application should establish terminal mode, install signal
handling, create or attach its input/output descriptors, and restore state on
all exit paths. Keep restoration separate from rendering so errors do not
leave the user's terminal in an alternate mode.

Signal callbacks are deferred. After registering one, watch
`ttytk::signals::notification_fd()` for readability and call
`ttytk::signals::dispatch_pending()` on the thread that owns your terminal
state. Multiple deliveries of the same signal can be coalesced; a resize
callback should read the latest size rather than count notifications.

Closing a PTY descriptor does not reap its child. Call `PTY::wait()` when
the child exits, or reap `PTY::child_pid()` through your own process manager.
An IPC listener does not unlink its filesystem socket path on destruction;
the application owns that cleanup.

## Shells and PTYs

Use `PsuedoTerm` when the child must believe it is connected to a terminal.
Use TTyUtils `Shell` for command orchestration where captured pipes or
pipelines are sufficient. Use TTyUtils `Terminal` when the child output must
be interpreted and displayed as a terminal session.

`MuxTools` and `EmbedTools` compose PTYs into multiplexed or nested
applications. They should remain at the boundary: the screen model still
belongs to TTyTk and the application policy belongs to TTyUtils.

## Network and local communication

TTyTk supplies synchronous TCP and local IPC primitives through
`ServerNetUtils` and `P2PNetUtils`. TTyUtils exposes transport building blocks
through `NetLink`, `Telnet`, `Serial`, and `P2P`. The dependency-free build
does not implement TLS or SSH; a TCP connection is not a secure fallback.

The higher-level remote stack is:

```text
NetLink
  ├── SSH / Telnet / Serial
  ├── P2P
  └── Roam / Multiplex / SessionShare
```

Treat authentication, host identity, and remote clipboard access as explicit
policy. The transport layer should report errors and state transitions rather
than silently retrying unsafe operations.

## Event loop boundary

TTyTk does not own a scheduler. Its OS calls may block depending on the
operation and descriptor flags. TTyUtils owns coroutine awaitables and
scheduling in `EventLoop`. A TTyTk caller can use another scheduler by polling
non-blocking descriptors and passing completed input to the same parser or
state object.


## TLS and SSH

With `TTYPACK_WITH_TLS`, use `net::TlsContext::client(ca_file)` to load a
private CA (omit the argument for the platform trust store). Use
`TlsContext::server(certificate_chain, private_key)` to serve TLS; passing
a client CA additionally requires a verified client certificate. TLS 1.2+
and host/IP verification are mandatory for clients. There is no plaintext
fallback.

```cpp
auto ctx = net::TlsContext::client("trusted-ca.pem");
auto stream = net::TlsStream::connect(ctx, {"127.0.0.1", 443}, "service.example");
if (stream) {
    (void)stream->write("hello");
}
```

With `TTYPACK_WITH_SSH`, verify a pinned SHA256 fingerprint or an explicitly
supplied OpenSSH known_hosts file before sending credentials. A name-only
entry never establishes trust. Known_hosts CA/revocation markers are
rejected rather than silently ignored. For TOFU, negotiate with
`Session::handshake`, show `host_key_sha256()` to the operator, and pin the
independently verified fingerprint before calling `verify` and `auth`.

```cpp
ssh::KnownHosts known;
known.file("/home/user/.ssh/known_hosts");
if (auto s = ssh::Session::connect({"server.example", 22}, known)) {
    if (s->auth(ssh::Auth::key_file("user", "/home/user/.ssh/id_ed25519"))) {
        auto ch = s->open_pty();
        if (ch.connected()) (void)ch.resize(100, 30);
        auto files = s->sftp();
        auto info = files.stat("/home/user/report.txt");
    }
}
```

Channel requests, SFTP and TLS I/O are synchronous with library/transport
timeouts; run them off the event-loop thread and serialize operations on a
shared SSH session or TLS connection. DNS and TCP connect use the ordinary
synchronous Link API. Channels support exec, shell, subsystems and direct
TCP forwarding; `listen_forward` requests a remote bind. Application
code must relay the returned channels. No SSH server or OpenSSH host
certificate/CA validation is implemented.

## Authenticated session sharing

Sharing uses the TTS1 protocol over verified TLS (not a Noise-compatible
P2P wire protocol). Host and guest explicitly select an endpoint and trust
configuration. The host generates a one-time 256-bit bearer invitation,
stores its digest, limits its lifetime, and chooses read-only or read-write
permission. A stolen unused invitation grants the same capability, so
deliver it privately. Use client certificates as an additional gate when
required.

```cpp
share::Host host;
auto server = net::TlsContext::server("server.pem", "server.key");
if (host.listen({"127.0.0.1", 9000}, server)) {
    auto invitation = host.invite(share::Permissions::ReadOnly);
}
```

After securely sending the invitation out of band, the guest calls
`Guest::join(address, client_context, server_identity, invitation)`.
The host calls `accept()` when its listener is readable and retains each
authenticated `Peer`. Use `Peer::output` to transmit terminal bytes (for
example from `Terminal::on_output`), and `Guest::pump` to feed an emulator.
For read-write peers `Peer::apply(terminal)` accepts validated input or
resize events. The host never creates a shell from an invitation.
Close a Peer to revoke an active connection; Host::revoke invalidates an
unused invitation. Read-only peers sending input are disconnected server-side.

The caller owns session selection, initial screen synchronization, fan-out
queues, threading, rate limiting, connection teardown, and guest presentation.
Never expose a terminal with secrets to an untrusted guest. This is a library,
not a turnkey public daemon, NAT traversal or roaming service.

## Integration tests

`TTyUtils-SecureTransport` uses temporary test certificates via
`TTYPACK_TEST_TLS_CERT` and `TTYPACK_TEST_TLS_KEY`. It tests direct TLS and
the sharing protocol. `TTyUtils-SSHIntegration` uses an explicitly supplied
local test SSH server through the environment variables
`TTYPACK_TEST_SSH_PORT`, `TTYPACK_TEST_SSH_USER`, `TTYPACK_TEST_SSH_KEY`,
`TTYPACK_TEST_SSH_KNOWN_HOSTS`, and `TTYPACK_TEST_SFTP_FILE` (an unused
remote pathname). Set `TTYPACK_TEST_SSH_FORWARD=1` when TCP forwarding is permitted. Set `TTYPACK_TEST_SSH_PTY=1` for a server permitted to
create PTY login sessions. These tests skip with status 77 when the required
fixture is absent. Never use production keys or paths for fixtures.
