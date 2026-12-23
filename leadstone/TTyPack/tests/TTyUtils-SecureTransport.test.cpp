#include <TTyUtils/TTyUtils-SessionShare.hpp>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <netinet/in.h>
#include <thread>

using namespace ttyutils;
using namespace std::chrono_literals;

#ifdef TTYPACK_WITH_TLS
static auto addr(int fd) -> net::Addr {
    ::sockaddr_in bound{};
    ::socklen_t size = sizeof(bound);
    assert(::getsockname(fd, reinterpret_cast<::sockaddr*>(&bound), &size) == 0);
    return {"127.0.0.1", ntohs(bound.sin_port)};
}

#endif
int main() {
#ifndef TTYPACK_WITH_TLS
    assert(!net::tls_available && !net::TlsContext::client().valid());
    assert(!share::Guest::join("anything").connected());
#else
    // Fixture is a generated test-only certificate, never a production key.
    const auto* cert = std::getenv("TTYPACK_TEST_TLS_CERT");
    const auto* key = std::getenv("TTYPACK_TEST_TLS_KEY");
    if (!cert || !key) return 77;
    const auto client = net::TlsContext::client(cert);
    const auto server = net::TlsContext::server(cert, key);
    assert(client.valid() && server.valid());
    assert(!net::TlsContext::server(cert, "/nonexistent").valid());
    // Direct TLS with server authentication and binary data.
    {
        int fds[2];
        assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
        std::thread thread([&] {
            auto tls = net::TlsStream::accept(server, net::Link(fds[0]));
            assert(tls && tls->protocol().starts_with("TLSv1."));
            char data[3];
            assert(tls->read_exact(data, sizeof(data)) && std::string_view(data, 3) == std::string_view("a\0b", 3));
            assert(tls->write("ok"));
            assert(tls->shutdown());
        });
        auto tls = net::TlsStream::client(client, net::Link(fds[1]), "localhost");
        assert(tls && tls->write(std::string_view("a\0b", 3)));
        char data[2];
        assert(tls->read_exact(data, 2) && std::string_view(data, 2) == "ok");
        assert(tls->shutdown());
        thread.join();
    }
    // Wrong peer identity must fail before application data is exchanged.
    {
        int fds[2]; assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
        std::thread thread([&] { (void)net::TlsStream::accept(server, net::Link(fds[0]), 2s); });
        assert(!net::TlsStream::client(client, net::Link(fds[1]), "wrong.example", 2s));
        thread.join();
    }
    // Mutual TLS requires a client certificate as well as a server certificate.
    {
        const auto mutual_server = net::TlsContext::server(cert, key, cert);
        const auto mutual_client = net::TlsContext::client(cert, cert, key);
        assert(mutual_server.valid() && mutual_client.valid());
        int fds[2]; assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
        std::thread thread([&] {
            auto tls = net::TlsStream::accept(mutual_server, net::Link(fds[0]), 2s);
            assert(tls && tls->write("mTLS"));
        });
        auto tls = net::TlsStream::client(mutual_client, net::Link(fds[1]), "127.0.0.1", 2s);
        char bytes[4];
        assert(tls && tls->read_exact(bytes, sizeof(bytes), 2s) && std::string_view(bytes, 4) == "mTLS");
        thread.join();
        assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
        std::thread rejected([&] { assert(!net::TlsStream::accept(mutual_server, net::Link(fds[0]), 2s)); });
        auto unauthenticated = net::TlsStream::client(client, net::Link(fds[1]), "localhost", 2s);
        if (unauthenticated) assert(!unauthenticated->read(bytes, sizeof(bytes), 2s));
        rejected.join();
    }
    share::Host host;
    assert(host.listen({"127.0.0.1", 0}, server));
    const auto endpoint = addr(host.fd());
    auto exchange = [&](std::string token, auto host_action, auto guest_action) {
        std::thread thread([&] {
            ::pollfd pfd{host.fd(), POLLIN, 0};
            assert(::poll(&pfd, 1, 2000) == 1);
            auto peer = host.accept(2s);
            host_action(peer);
        });
        auto guest = share::Guest::join(endpoint, client, "localhost", token, 2s);
        guest_action(guest);
        thread.join();
    };
    const auto read_only = host.invite(share::Permissions::ReadOnly);
    assert(read_only.size() == 64);
    exchange(read_only, [](auto& peer) {
        assert(peer && peer->permission() == share::Permissions::ReadOnly && peer->output("hello"));
    }, [](auto& guest) {
        assert(guest.connected() && !guest.input("forbidden") && !guest.resize(1,1));
        term::Emulator e(2, 5);
        assert(guest.pump(e) && e.screen()[0] == "hello");
    });
    // Replay and random forged token denied.
    auto rejected_host = [](auto& peer) { assert(!peer); };
    auto rejected_guest = [](auto& guest) { assert(!guest.connected()); };
    exchange(read_only, rejected_host, rejected_guest);
    exchange(std::string(64, '0'), rejected_host, rejected_guest);
    auto revoked = host.invite(share::Permissions::ReadWrite);
    assert(host.revoke(revoked));
    exchange(revoked, rejected_host, rejected_guest);
    auto rw = host.invite(share::Permissions::ReadWrite);
    exchange(rw, [](auto& peer) {
        assert(peer && peer->permission() == share::Permissions::ReadWrite);
        auto input = peer->input();
        assert(input && input->bytes == "input" && !input->size);
        input = peer->input();
        assert(input && input->size && input->size->rows == 24 && input->size->columns == 80);
    }, [](auto& guest) {
        assert(guest.connected() && guest.input("input") && guest.resize(24, 80));
    });
    // Deliberately bypass Guest's local read-only checks: the host must reject input.
    const auto malicious = host.invite(share::Permissions::ReadOnly);
    std::thread thread([&] {
        ::pollfd pfd{host.fd(), POLLIN, 0};
        assert(::poll(&pfd, 1, 2000) == 1);
        auto peer = host.accept(2s);
        assert(peer && !peer->input(2s) && !peer->connected());
    });
    auto attacker = net::TlsStream::connect(client, endpoint, "localhost", 2s);
    assert(attacker);
    assert(share::detail::send(*attacker, share::detail::Kind::Invite, "TTS1" + malicious, 2s));
    assert(share::detail::receive(*attacker, 1, 2s));
    assert(share::detail::send(*attacker, share::detail::Kind::Input, "denied", 2s));
    thread.join();
#endif
}
